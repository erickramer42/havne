# Flash verification decisions

What a flash must check after its write, and the read-back a plugin may add. The sequence, its journal and recovery are in [flash.md](flash.md).

## ADR-0085: A format 4 flash declares its check, and may name a dump plan to read back

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0077's "Services are derived" (the check's id default) and the 2026-12-14 note of ADR-0066 (which read-back a plugin declares); every gate of ADR-0066 and ADR-0072 stands.

**Context:** ADR-0077 lets a format 4 flash leave `check` out, so ISO 14229-1's `FF01` applies and only the `pass` bytes are written. A module with no routine there refuses it, and a module's routine may answer its pass bytes at once, whatever was written (the 2026-12-17 note: a helper flash's check passes after a run that wrote nothing). A lowered flash with no check of its own would end WRITTEN with no word that the module took the image. Nor does every module upload what it holds: a read-back that is required would refuse every module that can't, and one that is guessed would read a range the plan never wrote.

**Decision:**

- **A check is required.** A format 4 flash plan declares one of two, and the loader refuses a flash plan with neither ("`<plan>`: a flash declares no check after the write"), as it refuses any plan of its kind before a request:
  - the **module's check routine**: its id and the `pass` bytes it answers when the image is good, as format 3's `check` and `pass`, now both written for each flash (no default id: `FF01` is not assumed present); or
  - a **helper CRC**: a routine of the plan's helper (ADR-0066's RAM window and start routines) that answers the CRC of each written region, which core compares with the CRC it computes from the file's bytes for that region. A differing or unanswered CRC ends RECOVERY_NEEDED as a failed check does.
- **The check is the verification.** It runs after the last sector and before the close, exactly where format 3's does, and a run that wrote nothing or was canceled never reaches it as a pass. A helper CRC is judged by core's own CRC, never by pass bytes the module chose.
- **`read_back` is optional.** A flash plan may name a dump plan of the same plugin and map in `read_back`, where the module can upload. The loader accepts it only where that plan reads by `read` or `upload` (never a kernel read) and its regions cover every region the flash writes; any other is refused at load. Where named, core reads each written region after the check as the 2026-12-14 note says and compares it byte for byte; only then does `ECUIO_OPERATION_CHECK_READ_BACK` rise. Where left out, the check stays the verification, without the bit, and the end's words say the image wasn't read back (2026-12-17 note). A module that can't upload names no dump plan and loses nothing; no key is `read_back: false`.
- **Both run inside the gate.** The read-back's requests are the dump plan's, passed by ADR-0072's `WireInMap` on the bound map; a helper CRC's start and its answer are the plan's declared requests under the protocol's ceiling. Neither adds a service no format 4 plan could already name.
- **Order of the build.** The loader's refusal and the schema, the simulated ECU's check with a module that passes at once, then `FlashSequence.tla`'s abstraction (the check step before the close; mutant: no check). Constant change: none; the ABI appends the plan's check and its `read_back` name with the build.

**Why:** A flash that ends on a check the module may answer without looking is the one an owner can't tell from a good one; a required check keeps the end's words true, and a helper CRC gives a module with no routine of its own a check core computes itself. An optional read-back keeps what a dump gives where a module uploads and costs a module that doesn't nothing. Refused: a default `FF01` check (a module without it passes or fails by its answer to a request nobody declared); a required read-back (modules that can't upload would be unflashable); a `read_back` of a plan from another plugin (its map isn't this one's); a bit set by a check alone (ADR-0066's CHECK_READ_BACK means the bytes were read).

**Assumptions:** the module's check routine, where declared, looks at what was written (the plugin author's word, shown by a bench run); a helper's CRC code is the author's and runs under ADR-0066's helper gates, and core's own CRC of the file is the reference.
