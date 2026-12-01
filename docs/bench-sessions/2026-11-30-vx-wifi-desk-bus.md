# ELM327 BENCH session: the VX over WiFi on a desk bus

**Date:** 2026-11-30, from about 18:04  **Adapter:** OBDX Pro VX <MAC>, its WiFi access point: `elm327://192.168.4.1:23?profile=obd2`
**Machines:** the dev machine (Windows), on Ethernet for its internet, its WiFi on the VX's network; the simulated ECU on the same machine in WSL
**Havne build:** dev `e9e194c8`, `havne-cli` Release; the sim's `havne-cli` an 11-29 dev build
**Bus:** a desk bus, no car: the VX's OBD side on the bench harness, an Innomaker USB2CAN as WSL's `can0` at 500 kbit/s, `havne-cli sim "mock://sim" --on can0 --desk-bus` answering on 0x7E8. CAN OBD-II, ISO 15765, 11-bit IDs.
**Evidence:** the five recordings and their `info` output (kept local), and the run notes below.

## Purpose

BENCH prep #20's open half on a responding bus: whether the 8-signal stall over the VX's WiFi on native Linux ([2026-11-08-linux-car](2026-11-08-linux-car.md): 10 gaps of 1.2-3.0 s in 71 s) shows on Windows. The run with no bus ([2026-11-30-vx-wifi-windows](2026-11-30-vx-wifi-windows.md)) could not test it: polling never started.

## Runs

`havne-cli log <uri> <folder> --signal <name>... --seconds 70`, the signals as the Linux run's (1 is RPM; 4 adds Vehicle Speed, Engine Load and Throttle Position; 8 adds Coolant Temp, Intake Air Temp, MAF and Barometric Pressure), then `havne-cli info <recording> --gap 1.2`.

| Signals | Frames in 70 s | Values | `info` |
|---|---|---|---|
| 1 | 2,853 (40.8 a second) | 2,826 | no finding |
| 4 | 3,268 (46.7 a second) | 12,940 | one rate drop of 1.0 s at 38.5 s; no gap |
| 8 | 3,197 (45.7 a second) | 18,980 | one gap of 2.0 s at 31.0 s; no link alarm |

The wired control, the same signals over the VX's USB port (`elm327://COM4?profile=obd2`) on the same desk bus:

| Signals | Frames in 70 s | Values | `info` |
|---|---|---|---|
| 8 | 3,346 (47.8 a second) | 19,874 | no finding |
| 4 | 3,373 (48.2 a second) | 13,352 | no finding |

At 8 signals the stall shows over WiFi on Windows too, once in 70 s against the Linux car run's 10, and not over USB: it is the VX's WiFi link's. WiFi also ran 3-5% fewer requests a second than USB.

## The reconnect after a close

The 4-signal run first connected seconds after the 1-signal run closed and failed: TCP opened, but the VX did not answer `AT Z` within 5 s (`the adapter on 192.168.4.1:23 didn't answer ATZ within 5 s`); the 8-signal run's connect 5 s later failed the same way. A few minutes later a connect ran clean with no power cycle, and with 30 s before each connect both runs above opened normally. The no-bus run's connect 5 s after a close ([2026-11-30-vx-wifi-windows](2026-11-30-vx-wifi-windows.md), R3) did not show it.

## Setup notes

- Before the run the VX's network was not listed; a power cycle of the VX brought it back.
- The machine's internet stayed on Ethernet throughout: the WiFi took no default route.
