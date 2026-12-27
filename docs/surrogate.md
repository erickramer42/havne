# The J2534 surrogate

The surrogate is the out-of-process host that loads a vendor J2534 DLL
and relays the session's calls over a pipe ([ADR-0025](adr/j2534-backend.md);
[ADR-0008](adr/j2534.md) and [ADR-0014](adr/j2534.md) for the design
and its single-threaded shape). This is its operational detail on
Windows ([ADR-0070](adr/j2534-backend.md) for the Linux child); [j2534.md](j2534.md) covers the rest.

**Spawn.** The client opens the session log, finds the exe, and creates
the pipe and the job object. It launches the surrogate (`<exe> <dll> <pipe>`) suspended, inside a `KILL_ON_JOB_CLOSE` job.
**The child connects the pipe FIRST**, then loads the DLL, resolves its
exports, and performs `PassThruOpen` only when `OP_OPEN` arrives, inside
the request loop. The child's startup (resumed to its pipe connected)
times out after 8 s, and so does `OP_OPEN`'s reply.

**Build fingerprint.** The client and the child compile the shared headers in
separate trees, so each carries `ECUIO_SUR_FINGERPRINT`, 32 bits of a SHA-256
over `j2534_ptypes.h` and `surrogate_protocol.h`
(`generated/ecuio/sur_fingerprint.h`). `OP_OPEN` carries the client's; a child
with a different one answers `STATUS_FAILED` without calling the vendor, and
every child echoes its own in the reply, which the client checks too. Either way
the open fails with `ECUIO_ERR_SURROGATE_FAILED` and the session log names both.

- **The exe** is chosen by the DLL's architecture:
  `ecuio-j2534-surrogate.exe` for x86, `ecuio-j2534-surrogate-x64.exe`
  for anything else, each the one next to the running app or at
  `ECUIO_SURROGATE_EXE` / `ECUIO_SURROGATE_X64_EXE` (an absolute path to
  an existing file of that exe's name, or the open fails with the reason
  in the session log). A missing exe fails the session ("no surrogate
  (<exe>): none next to the app"); nothing falls back to loading the DLL
  in the app. The exe is passed as the application name, so
  `CreateProcess` never searches for it.
- **The pipe** is `\\.\pipe\ecuio-j2534-<pid>-<seq>-<32 hex>` (the hex
  from `BCryptGenRandom`), created with `FILE_FLAG_FIRST_PIPE_INSTANCE`,
  `PIPE_REJECT_REMOTE_CLIENTS`, one instance and a DACL granting the
  current user alone (the default would let any local user take the only
  instance before the child). `ecuio_j2534_sur_create_pipe`
  (`core/src/transports/j2534_surrogate_pipe.cpp`) makes it; `J2534PipeTest` checks
  each protection.
- **Handles and text:** the child inherits the session log and nothing
  else (a `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` names that one handle; the
  client clears its inherit flag right after the spawn). The DLL path
  reaches the child as UTF-16 (`wmain`), so a non-ASCII path loads.

**Session log.** Each session has one log file holding both halves:
the child's stdout/stderr and the client's own lines.
- **Where:** `%TEMP%\ecuio-surrogate.log`. Each spawn takes that name
  and keeps the log it replaces as
  `ecuio-surrogate.<YYYYMMDD-HHMMSS-mmm>.log`; the newest 50 are kept. A
  session that can't take the fixed name (another session, or a reader
  without delete share, holds the last log) gets
  `%TEMP%\ecuio-surrogate-<pid>-<n>.log` instead of running without a
  log. `ecuio_j2534_sur_log_path()` returns the session's path (UTF-8),
  and the client's second line names it. A tail that doesn't share delete
  access (PowerShell's `Get-Content -Wait`) pins the fixed name, so the
  next session writes elsewhere: read the client's `open: log` line.
- **Stamps:** both sides stamp local wall-clock time (`HH:MM:SS.mmm`)
  and write whole lines in one call, so the file reads as one timeline.
  Child lines start `[surrogate `; client lines start `[sur `.
- **The child logs** each startup stage, and the vendor status of every
  `OPEN`, `CONNECT`, `DISCONNECT`, `IOCTL`, `START_FILTER` and
  `STOP_FILTER`. It logs `OP_WRITE` when its status or written count
  changes, and `OP_READ` when its status changes or frames arrive:
  about 10 lines/s while an ECU answers.
- **Payloads, opt-in:** with `ECUIO_SUR_LOG_FRAMES=1` in the app's
  environment (read once, at spawn; Record sessions in Settings sets it,
  [ADR-0017](adr/recordings.md)), the child also logs every message it
  writes and every one the vendor returns, before anything is dropped,
  with the 4-byte CAN ID included (a reply with 4 data bytes is
  `len 8`). Each vendor call that brought messages adds an `OP_READ call`
  line (timeout, count asked and got, status, and how long the vendor
  held it):

  ```
  OP_WRITE frame: status 0, tx 0x00000040, len 6: 00 00 07 E0 01 0C
  OP_READ frame: status 0, rx 0x00000000, ts 4097, len 8: 00 00 07 E8 41 0C 1F 40
  ```

  Indications are logged too, marked "(indication, not delivered)".
  Bytes past 64 are counted (`+N`), not shown.
- **The client logs** the spawn first (child pid, exe, DLL, then the
  log path), while the child is still suspended. After that it logs
  only trouble: a rejected or missing exe, a failed pipe, job or
  CreateProcess; a handshake timeout; a blocked `OP_OPEN` and the
  child's decoded exit code; a refused `PassThruOpen` or
  `PassThruConnect`; transaction failures, desyncs and skewed replies;
  frames dropped with a late `OP_READ` reply.
- **stderr:** the client never writes to the host's stderr: the shared
  core keeps the handle it found at load, and a host that moves its
  stderr (`dup2`, as pytest's capture does) closes it, so a later pipe
  reusing the value would take the line and desync the child's request
  stream. A session whose TEMP and current folder take no log file keeps
  none, and its client lines are dropped.

**Late replies.** When a transaction times out, the client remembers
its request ID and, before the next request, reads and discards that
late reply so the next isn't paired with it. A late `OP_READ` reply's
frames are dropped with it (`drain_pending: dropped N frame(s)`) and the next frame carries `BUFFER_OVERFLOW`;
that takes a read the child answers more than 500 ms past its own timeout. A segmented write's deadline adds the vendor's timeout and 2 ms a consecutive frame (`write_deadline_ms`).

**Unresponsive children.** If the late reply doesn't arrive within the next
request's timeout either, the child is wedged, not slow: the client logs `child
unresponsive` and every later transaction fails at once, since otherwise a
teardown would pay a full 3 s per filter; a failed pipe does the same. Close then kills the child through
the job object without waiting for a polite exit. A disconnect from a wedged
child costs about 6 s at worst.

**Replies out of step.** The child answers one reply per request, in order, so
a reply whose request ID isn't the request's (a write that timed out but went
through; a skewed child) means this request's own reply is still in the pipe.
The client logs `DESYNC` and marks the child unresponsive as above: later calls
fail at once ("Adapter fault" on the session's reads) and close kills the
child.

The wire itself is the diagnostic:
- Handshake times out, child alive: process startup stalled before any
  vendor code ran.
- Pipe connected: the child started; the DLL isn't loaded yet.
- Child exits before answering `OP_OPEN`: its exit code names the stage,
  4 (the DLL didn't load) or 5 (an export is missing).
- `OP_OPEN` answered: the DLL loaded and all nine exports resolved. Then
  either the fingerprints differ (the vendor was never called), or
  `PassThruOpen` returned a device ID or a refusal. After either failure
  the client shuts the child down.
- `OP_OPEN` unanswered, child alive: the vendor is blocked in `DllMain`
  or `PassThruOpen`, typically waiting for absent hardware. On timeout
  the client terminates the child, since a single-threaded child stuck
  in vendor code can't answer `OP_SHUTDOWN`. Only a reply that *timed
  out* counts as blocked: a broken pipe means the child is exiting with
  code 4 or 5, so the client waits for the exit and decodes it.
- A failed handshake cancels the pending `ConnectNamedPipe` before the
  client releases its event and pipe.

**One thread, one request at a time** ([ADR-0014](adr/j2534.md)). The child
reads a request, makes at most one vendor call, writes the response and loops,
so vendor calls are serialized by construction and no lock exists. The vendor
status in each response is data: a refused ioctl, a failed filter stop or an
empty read is answered and the loop continues. Only `OP_SHUTDOWN` or a broken
pipe ends it, after which the child disconnects any open channel, closes the
device and unloads the DLL. Open state is tracked with explicit flags, not by
treating ID 0 as "none": J2534 doesn't reserve 0. A vendor call that never
returns leaves the child hung; the client's transaction times out and the
kill-on-close job reaps it. `ecuio_j2534_sur_close` returns `ECUIO_OK` only when
the child was still running, answered `OP_SHUTDOWN` and exited 0 (on Linux the
child writes its code, bad arguments' too, to descriptor 4 before returning; no
byte (a library's `exit`) fails the open as a load failure, else the close), else
`ECUIO_ERR_SURROGATE_FAILED` with a session-log line; the transport ignores it
at teardown and the tests' closes assert it.

## Child exit codes

These are the first thing to check when a spawn fails. The client
decodes the code into the session log (`open: child exited with code N
(...)`). On exit 5 the child's lines name every missing export, so the
log alone identifies the gap; `dumpbin /exports` is the cross-check for
x86 name decoration.

| Code | Stage that failed |
|---|---|
| 1 | Argument count |
| 2 | Retired (attached the shared ring before ADR-0014). Not reused. |
| 3 | Retired (mapped the ring view and event before ADR-0014). Not reused. |
| 4 | `LoadLibrary` of the vendor DLL |
| 5 | A mandatory export is missing (on x86, check export name decoration) |
| 6 | Reserved. |
| 7 | Couldn't connect to the app's pipe |

## Environment knobs

Test-oriented; a release child reads no `ECUIO_SUR_TEST_*` knob. The
fake's knobs are read by whichever fake instance serves the session, the
child's included (the child inherits the parent's environment, so an x64
test process arms the x86 child's fake).

- `ECUIO_SUR_OPEN_MS`: replaces the 8000 ms window for `OP_OPEN`'s reply
  (floor 100 ms), not the child's startup.
- `ECUIO_SUR_TEST_FINGERPRINT`: replaces the child's build fingerprint,
  so it refuses every `OP_OPEN`.
- `ECUIO_SUR_TEST_REPLY_TWICE=<opcode>`: the child sends its first reply
  to that opcode twice (never `OP_READ`'s), putting the pipe one reply
  behind. `ECUIO_SUR_TEST_SKEW=<opcode>`: its first reply claims more
  than the wire carries (an `OP_READ` two frames, an `OP_IOCTL` a
  `data_len` past `ECUIO_SUR_IOCTL_DATA_MAX`, any other opcode but
  `OP_OPEN` and `OP_SHUTDOWN` a frame); the frames are never sent.
  `ECUIO_SUR_TEST_SPLIT_REQUEST=<n>`: the child reads the first request
  in two pieces, `n` bytes then the rest, as a byte-mode pipe may.
- `ECUIO_FAKE_CONTROL`: names the fake's control page
  (`tests/fakes/fake_control.h`), a named shared-memory page the test process
  creates. A knob set there overrides the environment variable of the
  same name and takes effect mid-session. A test also queues received
  messages on it, with any `RxStatus`, and reads what the fake publishes
  there: its writes, the last connect's parameters, the last filter
  started and stopped, its disconnects and closes, and its `ReadMsgs`
  calls. The layout is versioned (`kLayout`); a fake built from another
  layout ignores the page.
- `ECUIO_FAKE_OPEN_DELAY_MS`, `ECUIO_FAKE_IOCTL_DELAY_MS` (first ioctl),
  `ECUIO_FAKE_READ_DELAY_MS` (first `ReadMsgs`),
  `ECUIO_FAKE_DISCONNECT_DELAY_MS` (every disconnect): sleep first, max
  60000 ms: a vendor blocked or slow. The ioctl delay is tested at 3500
  (just past the client's 3 s transaction timeout) and 20000 (past both
  deadlines).
- `ECUIO_FAKE_EXIT_ON_READ=1`: the next `ReadMsgs` ends the process
  (exit 9), a vendor DLL that crashes, but only in a surrogate.
- `ECUIO_FAKE_ZERO_IDS=1`: device and channel IDs 0, read at open.
- `ECUIO_FAKE_READ_STATUS`: every `ReadMsgs` returns this vendor status
  with no messages (`0x09` a quiet bus, `0x07` a dead adapter);
  `ECUIO_FAKE_UNTOUCHED_COUNT_STATUS`: the status with the count and
  buffer left as passed, as a vendor that doesn't write its outputs on
  error. Both are re-read per call.
- `ECUIO_FAKE_WRITE_STATUS`: each `WriteMsgs` from a connect's
  `ECUIO_FAKE_WRITE_STATUS_FROM`th (default 1) returns this status unrecorded,
  the count as passed; `ECUIO_FAKE_WRITE_ZERO_COUNT=1`: it returns
  `STATUS_NOERROR` with a count of 0, a success for a message never
  sent. Both are re-read per call.
- `ECUIO_FAKE_SPEC_READ_SEMANTICS=1`: `ReadMsgs` follows J2534-1: up to
  `NumMsgs` messages, held until that many arrive or the timeout passes;
  `ERR_TIMEOUT` with a short batch on a nonzero timeout,
  `ERR_BUFFER_EMPTY` on an empty timeout-0 read. No filter gating.
- `ECUIO_FAKE_VX=1`: the fake behaves like the OBDX Pro VX as measured.
  Reads batch and hold like spec mode, but a short batch comes back
  `STATUS_NOERROR` and an empty read `ERR_BUFFER_EMPTY`. Each accepted
  write queues a TX indication (`RxStatus` `0x09`), its reply arrives
  4 ms later stamped from a 32-bit microsecond clock, and a read asked to
  wait 0 ms holds 50 ms. With `ECUIO_FAKE_NO_ACK`, a bus with no other
  node: the first three writes after each connect are accepted with no
  reply; every later one blocks 500 ms, fails `ERR_FAILED` with the count
  left at 1, and is echoed with `RxStatus` `0x201`.
- `ECUIO_FAKE_REPLY_DELAY_MS`: how long after a write its reply arrives
  (default 0, or 4 under `ECUIO_FAKE_VX`); `ECUIO_FAKE_PENDING=1`: each
  request is answered first with "response pending" (`7F <service> 78`).
- `ECUIO_FAKE_KEY_OFF_MS`: the ignition goes off this many ms after a
  connect's first `10 01`: every later `10 01` is accepted and answered by
  nothing, as `mock://sim?boot=keyoff:<ms>` does; `0` or unset keeps the
  key on. `ECUIO_FAKE_CLEAR_DELAY_MS` answers a `04` or `14 FF FF FF` that
  much later, after a `78` with `ECUIO_FAKE_CLEAR_PENDING=1`.
- `ECUIO_FAKE_UNSUPPORTED_NRC`: the code of the negative reply to an
  unsupported PID or DID, in hex or decimal, instead of `0x12` and
  `0x31`; `0` answers nothing.
- `ECUIO_FAKE_OPEN_STATUS`, `ECUIO_FAKE_CONNECT_STATUS`,
  `ECUIO_FAKE_FILTER_STATUS`, `ECUIO_FAKE_VBATT_STATUS`,
  `ECUIO_FAKE_VERSION_STATUS`: `PassThruOpen`, `PassThruConnect`,
  `PassThruStartMsgFilter`, `READ_VBATT` or `PassThruReadVersion`
  returns this status, and `PassThruGetLastError` describes the refusal.

## Wire ops

`surrogate_protocol.h`, append-only:

| # | Op | Notes |
|---|---|---|
| 1 | `OPEN` | `PassThruOpen`, after the build-fingerprint check; the DLL loads after the pipe connect, before this first request |
| 2 | `CONNECT` | `PassThruConnect` |
| 3 | `IOCTL` | Flattened `SCONFIG` pairs; whitelisted |
| 4 | `WRITE` | Single message, 64 bytes max |
| 5 | `READ` | `ReadMsgs` for one message with the caller's timeout; never a 0 ms wait. Returns the vendor status, and the message whole after the response |
| 6 | `SHUTDOWN` | |
| 7 | `DISCONNECT` | |
| 8 | `INJECT` | Test only; forwarded to the fake's `InjectFrame` |
| 9 | `START_FILTER` | Flat mask, pattern and flow-control arrays, 1-12 bytes |
| 10 | `STOP_FILTER` | |
| 11 | `GET_LAST_ERROR` | The vendor's text for its last failed call, in the reply's first 80-byte `text` field; `ERR_NOT_SUPPORTED` without the export |
| 12 | `READ_VERSION` | The firmware, DLL and API versions in the reply's three `text` fields; `ERR_NOT_SUPPORTED` without the export |

## Data plane

Reads travel over the pipe as `OP_READ`. The child asks the vendor for one
message a call with the caller's timeout (another after a call that brought
only indications, with what's left of the timeout), copies the message whole
(`ecuio_pt_rx_t`: `RxStatus`, the stamp and `Data` with the CAN ID in front, up
to `PASSTHRU_MSG`'s 4128 bytes) and writes it after the response, so a reply
carries at most one frame (`ECUIO_SUR_MAX_FRAMES_PER_READ`, 1). The child's
vendor buffer keeps room for 16 messages, so a vendor that returns more than it
asked writes into room of its own (the rest counted lost). The client reads a
reply exactly, in as many pieces as the pipe hands over, caches the frame and
hands it to the next `read_msg` call, sending a new `OP_READ` only when the
cache is empty; the transport makes each message a frame (`pump_one`), cut at
`ECUIO_FRAME_DATA_MAX` and marked `ECUIO_FRAME_FLAG_TRUNCATED` when longer. Its
transaction timeout is the read timeout plus 500 ms. A tree built from other
headers is refused at `OP_OPEN`, and a reply cut off part way, carrying frames
on another opcode's reply, or answering another request, marks the child
unresponsive.

**One message form each way.** Both backends build vendor messages with the
same functions in `j2534_ptypes.h`: `ecuio_pt_fill_msg` (a write, a filter's
mask, pattern and flow-control; zeroed, ISO 15765, `ExtraDataIndex` =
`DataSize`), `ecuio_pt_sconfig_flatten` / `_unflatten` and
`ecuio_pt_rx_from_msg`.

**Why one message, never 0 ms.** Per J2534-1, a read for N messages with a
nonzero timeout waits for all N and returns `ERR_TIMEOUT` with however many
arrived; the client delivers such a batch and consults the status only when it
is empty. The child asks for one message so the read answers as soon as it
arrives. No call asks for 0 ms (J2534-1: "return at once"; the VX holds it
about 50 ms), and none follows for the rest of a batch (the VX holds a call
asked to wait under 10 ms for about 10 ms, nearly always empty): messages
already queued come back in the next reads, each returning at once. A vendor
that holds every read for its full timeout is why reads hold at most 10 ms
while requests are served ([j2534.md](j2534.md#requests)). The VX returns a
short batch with `STATUS_NOERROR` and an empty read with `ERR_BUFFER_EMPTY`;
both are handled, as are frames under `ERR_TIMEOUT`.
