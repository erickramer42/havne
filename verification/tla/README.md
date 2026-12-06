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

Lines are main's at `44154fbe` and #86's head (`head` TRUE) at the
commit that last changed this table; a change to these functions
updates it.

| Action | main | #86 |
|---|---|---|
| `StartFlash` (the journal's first mark, ready) | `core_operation_flash.cpp:424` `flash_journal`; `operation_journal.cpp:461` `open` | `core_operation_flash.cpp:521` `flash_journal`; `operation_journal.cpp:553` `begin` |
| `StartRecovery`, `Choices` | `core_operation_flash.cpp:198` `flash_recovery_journal`, `:159` `pinned_copy`, `:113` `recovery_pins` | `core_operation_flash.cpp:296` `flash_recovery_journal`, `:171` `recovery_choice`, `:240` `recovery_retarget`, `:259` `journal_file_open` |
| `JournalPost`, `JournalFailStop` | `request_flash.h:300` `flash_step`, `:229` `flash_journal_holds`; `operation_flash.h:229` `flash_next` | `request_flash.h:310`, `:238`; `operation_flash.h:230` |
| `Flush` | `operation_journal.cpp:515` `loop` | `operation_journal.cpp:626` `loop` |
| `Offer` (the gate's compare-exchange) | `request_flash.h:198` `flash_offer` | `request_flash.h:206` `flash_offer` (`sent` is `erase_sent`) |
| `Answer` (`Positive`, `Silent`) | `operation_flash.h:371` `flash_reply`, `:311` `flash_positive`, `:403` `flash_silence`, `:365` `flash_moves_floor` | `operation_flash.h:377`, `:312`, `:409`, `:366`; `:371` `flash_erase_out` |
| `Cancel`, `CancelClean` | `operation_flash.h:413` `flash_cancel`; `core_operation.cpp:914` `ecuio_session_operation_cancel_clean` | `operation_flash.h:419`; `core_operation.cpp:868` |
| `Finish`, `FinishEnd` | `request_flash.h:338` `flash_finish`, `flash_end_code` above it | `request_flash.h:348`; `operation_journal.cpp:611` `post_before`; `operation_session.h:293` `flash_journal_goes_back` |
| `Close` | `core_operation.cpp:778` `ecuio_operation_closed`; `operation_journal.cpp:545` `close` | `core_operation_closed.cpp:57`; `operation_journal.cpp:671`; `operation_session.h:287` `flash_past_floor` |
| `Connect` (the hold, FILE_AT_HAND) | `core_recovery.cpp:64` `ecuio_recovery_open` | `core_recovery.cpp:84`, `:45` `at_hand`; `core_operation_flash.cpp:357` `flash_file_at_hand` |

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
| `held-by-floor`: a flash whose erase went out and was refused is held only past its floor | `JournalCoversPartWrite` |
| `whole-goes-back`: a recovery written whole and closed in its leave puts the earlier journal back | `WrittenEndsDone` |
| `journal-wait-forever`: a run waits for a journal writer that failed past the floor | `RunsEnd` |
| `at-hand-by-presence`: FILE_AT_HAND for any file at the path | `FileAtHandAdvisory` |
