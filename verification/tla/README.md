# The flash journal and recovery in TLA+

`FlashRecovery.tla` is the model of a module's flash, its journal and
its recovery that [ADR-0068](../../docs/adr/0068-formal-model-of-flash-recovery.md)
describes; `FlashRecovery.cfg` checks the safety properties and
`FlashRecoveryLive.cfg` that every run ends. Run them, and every
mutant, with:

```sh
scripts/tla_check.sh              # add --no-mutants for the two checks alone
```

It needs Java 11 or later and fetches tla2tools.jar into
`~/.cache/havne-tla` (`HAVNE_TLA_CACHE` moves it).

## Where each action comes from

Lines are main's at `44154fbe` and #86's head (`head` TRUE) at
`f914c4c6`; a change to these functions updates this table.

| Action | main | #86 |
|---|---|---|
| `StartFlash` (the journal's first mark, ready) | `core_operation_flash.cpp:424` `flash_journal`; `operation_journal.cpp:461` `open` | `core_operation_flash.cpp:519` `flash_journal`; `operation_journal.cpp:546` `begin` |
| `StartRecovery`, `Choices` | `core_operation_flash.cpp:198` `flash_recovery_journal`, `:159` `pinned_copy`, `:113` `recovery_pins` | `core_operation_flash.cpp:292` `flash_recovery_journal`, `:171` `recovery_choice`, `:230` `recovery_retarget`, `:249` `journal_file_open` |
| `JournalPost`, `JournalFailStop` | `request_flash.h:300` `flash_step`, `:229` `flash_journal_holds`; `operation_flash.h:229` `flash_next` | `request_flash.h:308`, `:236`; `operation_flash.h:229` |
| `Flush` | `operation_journal.cpp:515` `loop` | `operation_journal.cpp:619` `loop` |
| `Offer` (the gate's compare-exchange) | `request_flash.h:198` `flash_offer` | `request_flash.h:205` `flash_offer` |
| `Answer` (`Positive`, `Silent`) | `operation_flash.h:371` `flash_reply`, `:311` `flash_positive`, `:403` `flash_silence`, `:365` `flash_moves_floor` | the same lines |
| `Cancel`, `CancelClean` | `operation_flash.h:413` `flash_cancel`; `core_operation.cpp:914` `ecuio_session_operation_cancel_clean` | `operation_flash.h:413`; `core_operation.cpp:932` |
| `Finish`, `FinishEnd` | `request_flash.h:338` `flash_finish`, `flash_end_code` above it | `request_flash.h:346`; `operation_journal.cpp:604` `post_before` |
| `Close` | `core_operation.cpp:778` `ecuio_operation_closed`; `operation_journal.cpp:545` `close` | `core_operation.cpp:793`; `operation_journal.cpp:664` |
| `Connect` (the hold, FILE_AT_HAND) | `core_recovery.cpp:64` `ecuio_recovery_open` | `core_recovery.cpp:84`, `:45` `at_hand`; `core_operation_flash.cpp:353` `flash_file_at_hand` |

All paths are under `core/src/`.

## The mutants

Each `mutants/*.patch` changes one line of the spec; its first line
names the property TLC must then report broken and the configuration
it runs under.

| Mutant | Breaks |
|---|---|
| `hash-by-stamp`: a recovery takes the journal's file by its stamp, not its SHA-256 | `WritesJournaledFile` |
| `close-floor-by-reply`: a close judges the floor by the replies alone, not the request on the wire | `EndsTellTruth` |
| `retarget-keeps-images`: a recovery by another file keeps the old images in the journal | `SendsJournaledImages` |
| `ready-past-floor`: a flash that failed past its floor marks its journal ready | `JournalCoversPartWrite` |
| `journal-wait-forever`: a run waits for a journal writer that failed past the floor | `RunsEnd` |
| `at-hand-by-presence`: FILE_AT_HAND for any file at the path | `FileAtHandAdvisory` |
