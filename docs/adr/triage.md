# Triage decisions

## ADR-0079: Triage after another tool's failed flash, read only

**Status:** Accepted.

**Context:** A module another tool left part-written sits in its bootloader: it answers none of the default
session's reads, its peers log U0100, and a person can't tell whether it is alive or dead. Havne recovers only
its own journaled flash (ADR-0072), so the first help is a scan that says which modules still answer.

**Decision:**
- `havne-cli triage` and the app's Diagnostics **Copy triage** read each module as a scan does (identification,
  the emissions reads, UDS 19 01 and 19 02), then send one tester present, 3E 00, to a module none of those
  answered positively: `ecuio_session_probe_module` in `core.h`, through the DID read's slot, its own talk kind
  whose ceiling is 3E 00 alone. No session change, no clear, no write.
- The judgment (`cli/triage_lines.h`, shared by both front ends): `answering` on any positive read;
  `bootloader` ("answers, likely in its bootloader: recoverable over OBD by a flash tool") when it answers the
  tester present or a session request, refuses a read with 7E or 7F (not in the active session), or refuses
  its reads while a peer holds U0100 naming it; `refusing` when it only refuses; `not_answering` otherwise.
  Generic UDS cues only: U0100 names the engine ECU at 0x7E8 (ISO 15765-4); any other U0100 to U02FF is listed
  for the car, not tied to a module. A plugin may add a make's own cues.
- The output: one `triage` line a module (state, verdict, reasons, ids, codes) and, with `--text` or the
  app's button, a text for a support thread. Both leave out the VIN (09 02, F190), the serial (F18C) and any
  item the shape of a VIN.

**Why:** The cue that separates a module in its bootloader from a dead one is an answer to something no
default session refuses; 3E 00 is the least such request and changes nothing. Costs: a module whose
bootloader ignores 3E 00 and every read reads `not_answering`; a module that answers nothing in any session
is beyond any read.
