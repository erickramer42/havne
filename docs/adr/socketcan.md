# SocketCAN decisions

SocketCAN listening and requests. The other transports are in [transports.md](transports.md).

## ADR-0032: SocketCAN, listening

**Status:** Accepted. Amended by ADR-0040: a profile that requests runs on `socketcan://`, and the
listen-only rule here then holds for listening sessions only.

**Context:** Linux's CAN stack gives core every frame with the kernel's timing and no adapter doing protocol
work. A normal-mode controller acknowledges every frame and at a wrong rate sends error frames onto the car's
bus; listen-only never transmits. Interfaces are configured with `CAP_NET_ADMIN`.

**Decision:**
- `socketcan://<interface>` (`core/src/transports/socketcan_transport.cpp`) builds on Linux, Android excluded; elsewhere
  `NO_TRANSPORT`. The name is 1 to 15 of letters, digits, `_`, `-`, `.`.
- Core reads the interface, never configures it (section 2). Attach asks rtnetlink (`RTM_GETLINK`) and
  refuses with `LOAD_FAILED`: no such interface, not CAN, down, or a `can` controller not in listen-only mode
  (each naming the commands). One up at another rate than `?baud=` (500000 or 250000) is `BAD_URI`; `vcan` is
  accepted.
- URI (section 3): `socketcan://<interface>[?profile=][&baud=][&filter=<id>[/<mask>],...]`; `profile` is `raw`
  by default, and a listening session refuses a profile that requests (`NOT_IMPLEMENTED`) while broadcast
  profiles (`mock`) decode. `filter` is up to 8 IDs with optional masks on the socket (`CAN_RAW_FILTER`);
  above 0x7FF is 29-bit. `poll`, `probe`, `identify`, `txid` are not taken.
- Socket and worker (section 4): one non-blocking `CAN_RAW` socket with FD frames, error frames,
  `SO_TIMESTAMPNS` and `SO_RXQ_OVFL`. The worker waits in `poll` up to 100 ms and reads every frame onto
  channel 0, allocating nothing per frame. The first frame after a kernel drop carries
  `ECUIO_FRAME_FLAG_OVERFLOW`; error frames carry `ECUIO_FRAME_FLAG_ERROR` and are never decoded.
- Time (section 5, `socketcan_clock_step`, pure): the first frame takes the session's host time; each later
  one adds the kernel's delta since the frame before. A backward delta, or one putting the frame over a
  second after the read, means the wall clock stepped and the host's delta stands in. Never decreasing. A
  session's own echoes leave the clock alone, and a frame stamped up to 100 ms before the newest
  (`SOCKETCAN_CLOCK_REORDER_US`) takes the newest frame's time.
- Link health (section 6): frames arriving is `OK`; none for about a second is `VEHICLE_TIMEOUT`; a bus-off
  or restart error frame is `TRANSPORT_HARD_FAILURE` in one episode; the interface down or gone is a hard
  failure while the worker reopens the socket on a backoff of 100 ms doubling to 5 s.
- Session info (section 7): `ECUIO_BACKEND_SOCKETCAN` (6), `baud` the interface's rate (0 for `vcan`),
  `ECUIO_SESSION_INFO_LISTEN_ONLY`. Discovery is `ecuio_can_interfaces(list, capacity, &count)` in
  `ecuio/socketcan.h` (name, kind, up, rate, listen-only).
- `havne-cli play <uri> --to <interface>` (section 8) writes a session's frames to a virtual bus at the
  session's pace, only to `vcan` (`LOAD_FAILED`): a recorded or simulated frame never goes onto a real bus.
  FD needs MTU 72 or more; unfit frames, error reports and failed writes are skipped and counted.

**Why:** Listen-only is the safe default on a car: a wrong rate harms the car, and a log warning is read
after the fact. Refused: core setting the rate (needs root in every front end); a warning instead of
refusing; the host clock at read (a batch would share one time); `libsocketcan` (a dependency for about a
hundred lines).

## ADR-0040: SocketCAN requests: ISO-TP in core, and a controller that sends only after its first request proves the rate

**Status:** Accepted. Amends ADR-0032 sections 2 and 3.

**Context:** A SocketCAN interface is a bare controller: nothing answers a First Frame unless core does.
ISO 15765-4 sets N_As and N_Ar 25 ms, N_Bs 75 ms, N_Cr 150 ms; Flow Control (ClearToSend, BS 0, STmin 0)
within 25 ms of a First Frame; DLC 8; and a tester must stop disturbing the bus after an error on its first
request at a wrong rate. A controller retransmits a failed frame in hardware until error-passive or bus-off,
and core cannot take the interface down unprivileged.

**Decision:**
- ISO-TP is one module for every transport (section 1): `core/src/isotp.h`, pure, header-only, no I/O or
  clock, so every rule is a unit test and a fuzz target.
  - The receiver keeps one slot per reply ID (eight; 32 now), reassembles Single, First and Consecutive Frames, and
    with flow control on answers each First Frame with ClearToSend, BS 0, STmin 0. A Consecutive Frame later
    than N_Cr ends its message unfinished; a 32-bit escape length is refused. `elm327_isotp` is the receiver
    with flow control off and no timer, so ELM327 shares one reassembly (`fuzz_elm327_reply`).
  - The sender paces by the receiver's block size and STmin (0x00-0x7F ms, 0xF1-0xF9 as 100-900 microseconds,
    a reserved value as 127 ms); a wait frame restarts N_Bs; an overflow ends the send. The engine's longest
    request fits a Single Frame (**note 2026-12-25**: no longer, a longer one is sent multi-frame).
  - Every frame core sends has DLC 8, padded 0x00; shorter received frames are taken when they hold what
    their PCI says. Finished and dropped messages and unusable frames are counted, not logged per frame.
  - A segmented reply's Flow Control after a functional request goes on the physical request ID paired with
    the reply (0x7E0 for 0x7E8; `isotp_flow_control_id`), as does the J2534 `FLOW_CONTROL` filter.
- Which controller may send (section 2): `vcan` accepts any profile. A `can` controller in listen-only mode is
  `LOAD_FAILED` for a requesting profile; in normal mode `LOAD_FAILED` for a listening one. A requesting
  session on a `can` controller needs at attach: `?baud=` in the URI and equal to the interface's rate (else
  `BAD_URI`); one-shot mode (`CAN_CTRLMODE_ONE_SHOT`), the only way user space meets "stop sending at once"
  (`SOCKETCAN_SEND_NEEDS_ONE_SHOT` stays true); and error-active state. Core never sets a rate or mode;
  refusals name the commands. The safe order on a car is listen-only first with traffic present, then normal
  mode. Driver-offered modes (`IFLA_CAN_CTRLMODE_SUPPORTED`, Linux 6.0 and later) are read: a driver without
  the needed mode is refused first (`one_shot_unoffered`, `listen_only_unoffered`), naming a command only for a
  mode the driver offers. Wording is in `core/src/transports/socketcan_wire.h`.
- The first request proves the rate (section 3). The socket receives its own frames
  (`CAN_RAW_RECV_OWN_MSGS`); the echo confirms transmit. Until proven: an echo then a reply, or a Flow
  Control from the ECU, proves it; an echo with no reply proves it only if no error frame arrives within N_As
  after the echo, since an adapter may echo before any node acknowledges (`socketcan_proof_on`,
  `socketcan_proof_settle`); no echo and no error within N_As is sent again on the next pass, at most three
  times, then the next row; any error frame or state change, or no echo three times, stops all sending this
  session (`TRANSPORT_HARD_FAILURE`, one episode, telling the user to take the interface down and reconnect)
  and the session goes on listening. Once proven, link health is J2534's: a request with no echo is a failed
  write; bus-off is a hard failure, the session never sends again, and its failure ends once the bus reads clean.
  `vcan` starts proven (`ecuio_socketcan_set_vcan_unproven` is test-only). A long request's failure counts by reason
  (`socketcan_send_failed`): a refused write or unechoed frame is a failed write; no Flow Control in N_Bs is
  one module's silence; an overflow or an unfollowable Flow Control counts nothing.
- URI (section 4): `socketcan://<interface>?profile=obd2&baud=500000[&filter=<rx id>][&txid=][&poll=]
  [&probe=][&identify=][&diagnose=][&pack=]`: a requesting profile takes the request keys of `j2534://` and
  `elm327://` (`core/src/request/request_setup.h`); `filter` is then one receive ID (a mask or list is `BAD_URI`).
- Worker (section 5): the kernel filter passes the channels' reply IDs, request IDs (the echo) and error
  frames. A reassembled message reaches callbacks and engine as a J2534 or ELM327 message does (reply ID,
  service byte first, no PCI). Flow Control goes out in the pass of its First Frame; an echo is matched to its
  request and never dispatched; then timers, then due requests as Single Frames. Nothing is allocated per
  frame.
- The kernel's `can-isotp` is the independent peer: the simulated ECU answers through it, and conformance
  tests hold core's sender and receiver to it (each length to 4095).

**Why:** Core owns ISO-TP because `can-isotp` is a socket per request/reply pair, hides the frames the proof
needs, and cannot be shared with ELM327, tested on Windows or fuzzed. Refused: normal mode without one-shot
(a first request at a wrong rate would repeat until bus-off); a warning instead of refusing; core configuring
the interface. A normal-mode controller at a wrong rate still disturbs the bus from the moment it comes up;
the listen-only check first is the only guard and it is the user's step.

