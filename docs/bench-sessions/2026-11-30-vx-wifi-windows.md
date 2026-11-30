# ELM327 BENCH session: the VX over WiFi on Windows

**Date:** 2026-11-30  **Adapter:** OBDX Pro VX <MAC>, its WiFi access point: `elm327://192.168.4.1:23`
**Machine:** the laptop (Windows), on Ethernet for its internet, its WiFi on the VX's network
**Havne build:** dev `3c77b14f`, `havne-cli` Release
**Bus:** none. The VX on a powered USB hub of its own (one re-run on a desktop's USB port), no harness, no car; nothing sent to a vehicle.
**Evidence:** the wire logs (`ecuio-elm327.*.log`, kept local: no bus, so no identification replies in them) and the run notes below.

## Purpose

BENCH prep #20 on Windows: whether the 8-signal stall seen over WiFi on native Linux ([2026-11-08-linux-car](2026-11-08-linux-car.md)) repeats, plus the setup, a reconnect 5 s after a close, and leaving the network mid-session.

## Runs

| Run | What ran | Result |
|---|---|---|
| R1 | Connect and setup, `profile=raw` | Clean. `AT Z`'s prompt 34-51 ms after the command, the rest of the setup 2-15 ms; `AT I` `ELM327 v2.1`, `AT RV` `0.00V`, `STI` answered `?` (the VX has no STN `STI`); every setup command `OK` |
| R2 | 1, 4 and 8 signals, `profile=obd2`, `log --signal`, 70 s each, `ECUIO_SUR_LOG_FRAMES=1` | Not a test of the stall. With no bus every request answers `CAN ERROR` (about 210 ms, no node to acknowledge), and polling waits on identification: at 8 signals, 19 requests in 70 s (`01 00`, `01 04`, then `09 02` 13 times) about 5.2 s apart, and no signal's PID sent. Next: the desk bus (the sim on the Innomaker, the VX's OBD side on the bench harness) |
| R3 | Close, connect again 5 s later, `profile=raw` | Clean. The second connect's `AT Z` answered `ELM327 v2.1` in 42.5 ms; no `NO DATA` before it and no unasked `OK`: the stale reply seen on Android ([2026-10-28-android-2](2026-10-28-android-2.md)) did not show |
| R4 | Leaving the VX's network mid-session, `profile=raw`, 35 s, with the owner's OK | Recovered with no power cycle, slowly. The laptop left at 10 s; core reported a hard transport failure, closed the port at 10.3 s and reopened on the backoff (2 to 7 s). The laptop rejoined at 18.5 s, but no reopen within the 35 s run reached the VX; it answered again after the run, with no power cycle (below) |

## The VX's WiFi link drops with no bus

- **Two power sources, the same drops:** the VX on a powered hub, then on a desktop's USB port. Two 8-signal runs with no bus dropped the link: R2's run without `ECUIO_SUR_LOG_FRAMES` once (stuck about 45 s), and a re-run 3 times (at 5.4 s on the `01 00` retry, at 9.3 s as a setup failure reading `AT Z`'s reply, at 24.6 s on `09 02`). Two of the re-run's drops recovered on their own in 0.1-0.2 s; the third stayed until a laptop-side reconnect (`netsh wlan connect`).
- **Each drop came in the loop of `CAN ERROR` answers:** the VX sent no line for 5 s and the link closed. Other runs with no bus were clean (R2's 1- and 4-signal runs, its flagged 8-signal run, R3), so the drop is intermittent.
- **Recovery never took a power cycle of the VX:** a laptop-side reconnect, or the VX's TCP coming back on its own in under 0.3 s; a stuck drop took about 45 s. R4's deliberate drop recovered the same way, in more than 25 s.
- **The wired control:** the same 8-signal run with no bus over the VX's USB port (`elm327://COM4`) ran the full 70 s with no stall and no drop: the same 19 `CAN ERROR` answers to identification, the link steady, a clean close. The drops are the VX's WiFi side with no node answering, not core, the laptop's WiFi or power. Whether a responding bus avoids them waits on the desk-bus run.
