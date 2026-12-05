# ADR-0068: A model-checked spec of the flash journal and its recovery

- **Status:** Accepted; built for v0.9.2. The spec is checked by TLC; it
  proves nothing about the C++ it abstracts beyond the actions the
  table in [verification/tla/README.md](../../verification/tla/README.md)
  maps to code.
- **Date:** 2026-12-04.
- **Builds on:** [ADR-0066](0066-conversation-tier-and-write-gates.md)
  (the flash, its floor, the journal and the recovery; the part-written
  hold).

## Context

The flash journal and its recovery are where a mistake leaves a module
that won't start. Their rules are about states and timing: what the
journal on disk says at each step, which request moves the floor, what
a cancel, a close or a failed journal write does at each point, and
which file a recovery may send. Two pull requests on that code (the
journal's identity, #86, and the codes a run caused, #89) went through
several rounds of change requests, each a reviewer working through
interleavings by hand. Tests pin the cases someone thought of. A model
checker walks every interleaving of a bounded model, and the spec it
checks gives the next reviewer the flow written down.

## Decision

### 1. The spec is the gate artifact for flash and closing

`verification/tla/FlashRecovery.tla` models one module's flash, its
journal and every recovery, as the session sees them:

- the journal on disk (none, ready, writing, done; the images it names,
  the file it names with that file's SHA-256 and stamp, the pinned copy,
  how many sectors are written whole), and the writer thread that
  flushes marks and may fail;
- a flash from a copy, from the person's own raw file, or a restore of
  a raw file; a recovery by the same images, by the copy or file the
  flash pinned, by the journal's own file at its path, or by any other
  file over every sector;
- the run's requests (erase, `34`, one `36` per sector, `37`, the
  check), each answered positive, refused, `78` (a bounded number of
  times) or not at all, with what each may do to the module's memory;
- a cancel, a clean cancel racing the first erase's gate, and a session
  close at any step, with the request then on the wire possibly
  reaching the module;
- the file at the journaled path edited, removed, put back, or replaced
  by other bytes with the same size and last write.

A constant-per-behavior flag `head` chooses between the journal before
#86 (a recovery writes its new journal at once and may only resend the
journal's images or the pinned copy) and #86's (the journal is put back
when a recovery ends before its floor, a recovery may take any file, and
`ECUIO_RECOVERY_FILE_AT_HAND` is reported at connect). Once #86 is on
main, the other branch of each `IF head` goes.

### 2. What TLC proves

- `WritesJournaledFile`: a recovery from the journal's own file never
  sends a request toward writing while that file's SHA-256 differs from
  the one the journal names.
- `SendsJournaledImages`: no erase, `34` or `36` goes out unless the
  journal on disk says writing and names the images being sent.
- `EndsTellTruth`: WRITTEN or RECOVERED only when the module holds the
  images whole; an end that says nothing was written (a close, cancel
  or failure before the floor) only when the run changed nothing.
- `JournalCoversPartWrite`: a module that doesn't hold one image whole
  has a journal that says writing, and every sector that journal counts
  written holds its images.
- `RunsEnd`: every run ends, under weak fairness of the worker's steps,
  the journal writer and the module's answers.
- `FileAtHandAdvisory`: `ECUIO_RECOVERY_FILE_AT_HAND` names a file
  whose SHA-256 is the journal's, in every behavior where no file is
  replaced by other bytes of the same size and last write.

### 3. Its assumptions, stated

- **FILE_AT_HAND is advisory.** It is judged at connect by the file's
  size and last write, not its SHA-256 (ADR-0066). A file replaced by
  other bytes with the same size and last write (a timestamp copied
  across, or a coarse clock on a FAT card) is reported at hand wrongly;
  TLC finds that trace. The recovery that writes from it hashes the file
  and refuses it, which `WritesJournaledFile` proves.
- A refused request leaves the module as it was; the module's own check
  is the truth about what it holds.
- A module answers `78` a bounded number of times to one request.
- One session holds a module's journal at a time (the claim's lock).
- The bounds: two sectors, one block per sector, three runs for the
  safety properties and two for `RunsEnd` (whose file is never edited:
  edits don't bear on a run's end).

### 4. TLC runs in CI on the safety label

`scripts/tla_check.sh` fetches tla2tools.jar at a pinned version, checks
its SHA-256, runs both configurations and then each mutant under
`verification/tla/mutants/`: a one-change copy of the spec that must
break the property its first line names, so a property that stopped
being checked fails the job. CI's `tla` job runs it on a pull request
with the `safety` label, on pushes to main and on deep runs, in about a
minute.

### 5. The spec moves with the code

A change to the flash's machine, its journal, its recovery or the
close's verdicts (`operation_flash.h`, `request_flash.h`,
`core_operation_flash.cpp`, `operation_journal.*`, `core_recovery.cpp`,
`ecuio_operation_closed`) updates the spec and the README's table in the
same pull request, or its description says why the model is unchanged.

## Alternatives considered

- **More unit tests.** They pin the interleavings someone wrote down;
  the review rounds were about the ones nobody had.
- **A property-based test of the C++ instead.** It checks the code
  itself, but only samples, where TLC covers every state of the bounded
  model; the two answer different questions.
- **TLC on every pull request.** It adds a job to the light tier for
  changes that don't touch the flash; the safety label already marks
  the ones that do.

## Consequences

- A reviewer of a flash change reads the spec's action for the step in
  question and can ask TLC about a new interleaving instead of tracing
  it by hand.
- The spec abstracts: one module, two sectors, no identity reads, no
  closing steps beyond the verdict. A bug in what it leaves out, or in
  the mapping from code to action, passes TLC.
- The model and the table drift if a flash change skips section 5.

## Notes

- **2026-12-05, a refused erase may erase.** A run's `sent` marks an
  erase or `34` the adapter took, as the code's `erase_sent` does; the
  hold, a recovery's put-back journal and the close's verdict key on it
  instead of the gate. A refused erase may now erase its sector, so
  section 3's "a refused request leaves the module as it was" holds for
  every request but the erase. The mutant `held-by-floor` holds a flash
  by its floor alone and breaks `JournalCoversPartWrite`.
- **2026-12-05, a whole write never goes back.** `GoesBack` excludes a
  run written whole whose done mark is posted, as the code's
  `flash_journal_goes_back` does through `flash_whole`, so the finish,
  the report and the close agree. The close now ends such a run WRITTEN
  or RECOVERED, `Finish` counts its done mark as posted, and a new
  invariant, `WrittenEndsDone`, holds that a run ending WRITTEN or
  RECOVERED leaves a journal that doesn't say writing unless its writer
  failed. The mutant `whole-goes-back` drops the guard and breaks it: a
  recovery with no sector left to write, closed in its leave, put the
  earlier writing journal back.
