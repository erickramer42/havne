---------------------------- MODULE FlashRecovery ----------------------------
EXTENDS Naturals

CONSTANTS N, MaxRuns, MaxEdits, MaxPending, JournalCanFail, OverwriteSafe,
          RogueJournal, Faulty, Foreign, LabelHonest

\* Action to code (ADR-0068; files in core/src). Connect: a session's
\* start; hold is the session's part_written, set at a held end
\* (request_flash.h flash_finish), cleared by a recovery's start
\* (request_operation.h take_armed), clear in a new session. Close:
\* core_operation_closed.cpp ecuio_operation_closed. StartFlash:
\* core_operation_flash.cpp flash_journal (a writing journal makes the
\* flash its recovery: StartRecovery's ReflashChoices; an unreadable one is
\* not modeled), then take_armed and operation_flash.h flash_begin, whose
\* flash_select takes every sector of the plan: a flash and a restore write
\* each one whatever the module holds (flash_source_judged takes no copy but
\* the own restore's raw file; a restore takes no current copy). A flash of
\* the person's file (core_operation.cpp ecuio_session_operation_flash_file,
\* held to its SHA-256 by operation_restore.cpp file_named) runs as a
\* restore of a raw file: FlashSources' "restore" source, and over a writing
\* journal FileReflashChoices.
\* StartRecovery: core_operation.cpp through core_operation_flash.cpp
\* flash_recovery_journal and recovery_choice (Choices), or a flash over the
\* writing journal through flash_journal, recovery_begin and reflash_names
\* (ReflashChoices: any plan's image, the own restore file pinned or not;
\* the same image goes on from its written sectors), then take_armed and
\* operation_flash.h flash_begin_from. JournalPost: request_flash.h
\* flash_step's post. Flush: operation_journal.h journal_writer::loop.
\* JournalFailStop: request_flash.h flash_journal_holds. Offer:
\* request_flash.h flash_offer. Answer: operation_flash.h flash_reply and
\* flash_silence. Cancel: core_operation.cpp
\* ecuio_session_operation_cancel_clean (the plain _cancel calls it) and
\* operation_flash.h flash_cancel. Finish and FinishEnd: request_flash.h
\* flash_finish and flash_end_code. RefuseOutside: request_operation.h
\* refuse_unsent. EditFile and SameStampEdit: the file at the journaled
\* path changed outside core. PlanChanged: a plan or map of after that no
\* longer holds the journal's sector.
\* Not modeled: the journal's VIN key, the unread VIN's journal and the
\* person's pick of a candidate (core_operation_flash.cpp recovery_claim,
\* ECUIO_OPERATION_RECOVER_CANDIDATE): here one car's journal at one path.
\* Nor a reflash's plan of other sectors: recovery_pins refuses one that
\* doesn't hold every journaled sector, and every plan here writes Sectors.
\* The map at recovery (ADR-0072): a journal's sectors are judged again at
\* the run's start (operation_flash.h flash_begin_from and
\* flash_gate_begin through memory_map.h sector_in_map; request_operation.h
\* refuse_unsent). A journal of before may name a sector the current plan no
\* longer holds or that now meets boot ("out"); prot is the protected
\* memory such a sector reaches.
\* The helper (the kernel flash): every run, a recovery's too, downloads
\* and starts it ("hdl", "hstart": operation_run.h settle and take_helper,
\* operation_kernel_read.h helper_take, held by memory_gate.h wire_ok)
\* before its first erase; the module drops it on Close and at each run's
\* start (the leave before restarted it) and refuses an erase or a write
\* without it. Faulty FALSE gives a recovery no fault of its own, so
\* RecoveryCompletes says a replayed recovery can end RECOVERED.
\* run.erased and run.wrote are ECUIO_OPERATION_CHECK_ERASED and _WROTE
\* (request_operation_view.h checks_of), latched in operation_flash.h
\* flash_positive at an erase's and a block's positive answer.
\* A block the module answers 76 to may hold other bytes ("W") where
\* Faulty; only the check (operation_flash.h flash_checked, or the
\* read-back after it) tells, and checked is the set of sectors a check
\* compared since they last changed. A check whose result the run's journal
\* couldn't record (jw.failed: the writer's failure is sticky, so the disk
\* keeps the mark of before, short of N) is one the next run can't know:
\* blind holds those sectors until they change. A recovery resumes over
\* them, and its own check, which compares every sector, ends it short of
\* RECOVERED (EndsTellTruth). A same-image recovery of an
\* overwrite-safe plan goes on from the written sectors only while the
\* journal names fewer than all (core_operation_flash.cpp resume_from).
\* The module another tool left (ADR-0081, a design: StartForeign and the
\* "id" step map to no function yet). Foreign TRUE starts with memory
\* part-written and no journal. ecu is what the run cannot know: truth,
\* whether the plan's map lists the module's hardware; answers, whether the
\* module answers a binding identifier, before the plan's session or in
\* its bootloader; source, what the plan declares for a module that
\* answers none ("read": nothing; "label": an id a person confirms).
\* run.typed is the id the person gave, as the map judges it. LabelHonest
\* TRUE holds it to the module's own label. A write-class request of any
\* run to a module the map doesn't list may reach any address (prot), the
\* map being another module's. A first flash reads its identifiers before
\* its session and sends nothing where none is answered at a listed value
\* (FlashSequence's UnmatchedFirstSendsNothing), so StartFlash is offered
\* only there. A journal's conf says its id was a person's word: a run
\* over it passes the "id" step again. soiled: a run of ours changed the
\* memory. Not modeled: the ignition cycle asked before the entry, a map
\* picked among several, the file's marks.

Img == {"O", "A", "B"}
PlanImg == "A"
Sectors == 1..N
None == "none"

NoJournal == [st |-> "none", img |-> None, kind |-> None, src |-> None,
              hash |-> None, stamp |-> 0, pin |-> None, w |-> 0,
              out |-> FALSE, conf |-> FALSE]

IdleRun == [ph |-> "idle", rec |-> FALSE, img |-> None, base |-> 0,
            chosen |-> 0, done |-> 0, at |-> "done", floor |-> FALSE,
            asked |-> FALSE, sent |-> FALSE, canceled |-> FALSE,
            gate |-> "open", out |-> FALSE,
            due |-> FALSE, waits |-> 0, result |-> None, end |-> None,
            next |-> NoJournal, posted |-> FALSE, hand |-> FALSE,
            jhash |-> None, jfail |-> FALSE, erased |-> FALSE,
            wrote |-> FALSE, foreign |-> FALSE, id |-> None,
            typed |-> None, skip |-> FALSE]

IdleWriter == [pend |-> NoJournal, busy |-> FALSE, failed |-> FALSE,
               before |-> NoJournal, hasBefore |-> FALSE]

VARIABLES head, mem, disk, file, sess, hold, run, jw, runs, edits,
          atHandWrong, touched, stampKept, prot, wireOut, helper, ecu,
          soiled, checked, blind

vars == <<head, mem, disk, file, sess, hold, run, jw, runs, edits,
          atHandWrong, touched, stampKept, prot, wireOut, helper, ecu,
          soiled, checked, blind>>
mapped == <<prot, wireOut, helper, ecu, soiled, checked, blind>>
Kept(m) == {i \in checked : m[i] = mem[i]}

Settled(m) == \E v \in Img : \A i \in Sectors : m[i] = v
Whole(m, x) == \A i \in Sectors : m[i] = x
Live == run.ph \in {"run", "finish"}
Cur == run.base + run.done + 1
Moves == run.at \in {"erase", "open"}
PastFloor == run.floor \/ run.sent \/ (run.asked /\ Moves)
Stop(r, why) == [r EXCEPT !.at = "done", !.result = why, !.asked = FALSE]
Due == run.due /\ (run.at = "erase" \/ run.floor)
Writable == ~jw.busy \/ (jw.failed /\ run.floor)
Working == sess = "open" /\ run.ph = "run"
Clean == ~Faulty /\ run.rec
Written == run.result = "written"
FlashWhole == Written /\ run.ph = "finish"
GoesBack == run.rec /\ ~run.floor /\ ~run.sent /\ ~FlashWhole
WrittenEnd == IF run.rec \/ run.foreign THEN "RECOVERED" ELSE "WRITTEN"
Ended(e) == [IdleRun EXCEPT !.ph = "ended", !.img = run.img, !.end = e,
             !.jfail = jw.failed, !.erased = run.erased,
             !.wrote = run.wrote]

AtHand(j) ==
    IF j.kind = "plan" THEN j.img = PlanImg
    ELSE IF j.src = "F" THEN file.img # "gone" /\ file.stamp = j.stamp
    ELSE TRUE

ForeignMems == {[i \in Sectors |-> IF i = 1 THEN "P" ELSE "O"],
                [i \in Sectors |-> "E"]}

Init ==
    /\ head \in BOOLEAN
    /\ stampKept \in BOOLEAN
    /\ mem \in IF Foreign THEN ForeignMems ELSE {[i \in Sectors |-> "O"]}
    /\ ecu \in IF Foreign
               THEN [truth : {"listed", "unlisted"}, answers : BOOLEAN,
                     source : {"read", "label"}]
               ELSE {[truth |-> "listed", answers |-> TRUE,
                      source |-> "read"]}
    /\ soiled = FALSE
    /\ checked = {}
    /\ blind = {}
    /\ disk = NoJournal
    /\ file \in [img : Img, stamp : {0}]
    /\ sess = "closed"
    /\ hold = FALSE
    /\ run = IdleRun
    /\ jw = IdleWriter
    /\ runs = 0
    /\ edits = 0
    /\ atHandWrong = FALSE
    /\ touched = FALSE
    /\ prot = "O"
    /\ wireOut = FALSE
    /\ helper = FALSE

Connect ==
    /\ sess = "closed"
    /\ sess' = "open"
    /\ hold' = FALSE
    /\ atHandWrong' = (atHandWrong \/
                       (head /\ disk.st = "writing" /\ disk.kind = "restore"
                        /\ disk.src = "F" /\ AtHand(disk)
                        /\ file.img # disk.hash))
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, run, jw, runs, edits,
                   touched>>

CloseBefore ==
    IF head /\ GoesBack /\ Live /\ jw.hasBefore /\ run.posted
       /\ ~jw.failed
    THEN jw.before
    ELSE IF jw.busy /\ ~jw.failed THEN jw.pend ELSE disk

CloseRemoves == Live /\ ~PastFloor /\ ~run.rec

InFlight ==
    CASE Live /\ run.asked /\ run.at = "erase" ->
           {mem, [mem EXCEPT ![Cur] = "E"]}
      [] Live /\ run.asked /\ run.at = "block" ->
           {mem, [mem EXCEPT ![Cur] = "P"]}
      [] OTHER -> {mem}

Close ==
    /\ sess = "open"
    /\ ~(Clean /\ Live)
    /\ \/ /\ CloseRemoves
          /\ disk' = [CloseBefore EXCEPT !.st = "ready", !.w = 0]
       \/ /\ CloseRemoves
          /\ JournalCanFail
          /\ disk' = CloseBefore
       \/ /\ ~CloseRemoves
          /\ disk' = CloseBefore
    /\ jw' = IdleWriter
    /\ run' = IF Live
              THEN Ended(IF FlashWhole THEN WrittenEnd
                         ELSE IF PastFloor THEN "NEEDED" ELSE "NOTHING")
              ELSE run
    /\ sess' = "closed"
    /\ hold' = FALSE
    /\ mem' \in InFlight
    /\ touched' = (touched \/ mem' # mem)
    /\ soiled' = (soiled \/ (Foreign /\ mem' # mem))
    /\ checked' = Kept(mem')
    /\ blind' = blind \cap Kept(mem')
    /\ helper' = FALSE
    /\ UNCHANGED <<prot, wireOut, head, stampKept, file, runs, edits,
                   atHandWrong, ecu>>

FlashSources ==
    {[kind |-> "plan", img |-> PlanImg, src |-> "copy", hash |-> None,
      stamp |-> 0, pin |-> None]}
    \cup
    (IF file.img = "gone" THEN {}
     ELSE {[kind |-> "plan", img |-> PlanImg, src |-> "F",
            hash |-> file.img, stamp |-> file.stamp, pin |-> file.img],
           [kind |-> "restore", img |-> file.img, src |-> "F",
            hash |-> file.img, stamp |-> file.stamp, pin |-> None]})

Fresh(rec, x, base, chosen, next) ==
    [IdleRun EXCEPT !.ph = "run", !.rec = rec, !.img = x, !.base = base,
     !.chosen = chosen, !.at = IF rec /\ next.conf THEN "id" ELSE "hdl",
     !.foreign = rec /\ next.conf,
     !.due = TRUE, !.next = next]

StartFlash ==
    /\ sess = "open"
    /\ run.ph \in {"idle", "ended"}
    /\ ~hold
    /\ disk.st # "writing"
    /\ runs < MaxRuns
    /\ Foreign => (ecu.answers /\ ecu.truth = "listed")
    /\ \E s \in FlashSources :
        LET j == [st |-> "ready", img |-> s.img, kind |-> s.kind,
                  src |-> s.src, hash |-> s.hash, stamp |-> s.stamp,
                  pin |-> s.pin, w |-> 0, out |-> FALSE, conf |-> FALSE]
        IN /\ disk' = j
           /\ run' = Fresh(FALSE, s.img, 0, N, [j EXCEPT !.st = "writing"])
    /\ jw' = IdleWriter
    /\ runs' = runs + 1
    /\ touched' = FALSE
    /\ helper' = FALSE
    /\ UNCHANGED <<prot, wireOut, head, stampKept, mem, file, sess, hold, edits,
                   atHandWrong, ecu, soiled, checked, blind>>

Typed == IF LabelHonest THEN {None, ecu.truth}
         ELSE {None, "listed", "unlisted"}

ForeignOffered == Foreign /\ disk.st # "writing"

StartForeign ==
    /\ sess = "open"
    /\ run.ph \in {"idle", "ended"}
    /\ ForeignOffered
    /\ runs < MaxRuns
    /\ file.img # "gone"
    /\ LET j == [st |-> "ready", img |-> file.img, kind |-> "restore",
                 src |-> "F", hash |-> file.img, stamp |-> file.stamp,
                 pin |-> None, w |-> 0, out |-> FALSE, conf |-> FALSE]
       IN /\ disk' = j
          /\ run' = [Fresh(FALSE, file.img, 0, N,
                           [j EXCEPT !.st = "writing"]) EXCEPT
                     !.at = "id", !.foreign = TRUE]
    /\ jw' = IdleWriter
    /\ runs' = runs + 1
    /\ touched' = FALSE
    /\ helper' = FALSE
    /\ UNCHANGED <<prot, wireOut, head, stampKept, mem, file, sess, hold, edits,
                   atHandWrong, ecu, soiled, checked, blind>>

Retarget(x, src) ==
    [disk EXCEPT !.img = x, !.kind = "restore", !.src = src, !.hash = x,
     !.stamp = IF src = "F" THEN file.stamp ELSE 0,
     !.pin = IF head THEN None ELSE disk.pin, !.w = 0]

FileIs(x) == file.img = x
HashHeld == FileIs(disk.hash)

ReflashSources ==
    {[img |-> x, src |-> "copy", hash |-> None, stamp |-> 0, pin |-> None] :
     x \in Img}
    \cup
    (IF file.img = "gone" THEN {}
     ELSE {[img |-> x, src |-> "F", hash |-> file.img, stamp |-> file.stamp,
            pin |-> file.img] : x \in Img})

ReflashChoices ==
    {[by |-> IF disk.kind = "plan" /\ disk.img = s.img THEN "same" ELSE "other",
      img |-> s.img, hand |-> FALSE,
      rec |-> [disk EXCEPT !.img = s.img, !.kind = "plan", !.src = s.src,
               !.hash = s.hash, !.stamp = s.stamp, !.pin = s.pin]] :
     s \in ReflashSources}

FileReflashChoices ==
    IF file.img = "gone" THEN {}
    ELSE {[by |-> IF disk.img = file.img THEN "same" ELSE "other",
           img |-> file.img, hand |-> FALSE,
           rec |-> [disk EXCEPT !.img = file.img, !.kind = "restore",
                    !.src = "F", !.hash = file.img, !.stamp = file.stamp,
                    !.pin = None]]}

Choices ==
    {[by |-> "same", img |-> disk.img, rec |-> disk, hand |-> FALSE]}
    \cup
    (IF head /\ FileIs(disk.img)
     THEN {[by |-> "same", img |-> disk.img, hand |-> FALSE,
            rec |-> [disk EXCEPT !.kind = "restore", !.src = "F",
                     !.hash = file.img, !.stamp = file.stamp]]}
     ELSE {})
    \cup
    (IF disk.kind = "plan" /\ disk.pin # None /\ FileIs(disk.hash)
     THEN {[by |-> "pinned", img |-> disk.pin, hand |-> FALSE,
            rec |-> Retarget(disk.pin, disk.src)]}
     ELSE {})
    \cup
    (IF head /\ disk.src = "F" /\ HashHeld
     THEN {[by |-> IF disk.kind = "restore" THEN "same" ELSE "pinned",
            img |-> file.img, hand |-> TRUE,
            rec |-> IF disk.kind = "restore" THEN disk
                    ELSE Retarget(file.img, "F")]}
     ELSE {})
    \cup
    (IF head
     THEN {[by |-> "other", img |-> x, hand |-> FALSE,
            rec |-> Retarget(x, "copy")] :
           x \in Img \ {disk.img}}
          \cup
          {[by |-> "other", img |-> x, hand |-> FALSE,
            rec |-> Retarget(x, "F")] :
           x \in {y \in Img \ {disk.img} : FileIs(y)}}
     ELSE {})
    \cup ReflashChoices \cup FileReflashChoices

InMap(j) == ~j.out

StartRecovery ==
    /\ sess = "open"
    /\ run.ph \in {"idle", "ended"}
    /\ disk.st = "writing"
    /\ runs < MaxRuns
    /\ InMap(disk)
    /\ \E c \in Choices :
        LET from == IF c.by = "same" /\ OverwriteSafe /\ disk.w < N
                    THEN disk.w ELSE 0
            next == [c.rec EXCEPT !.st = "writing", !.w = from]
        IN /\ run' = [Fresh(TRUE, c.img, from, N - from, next) EXCEPT
                      !.hand = c.hand, !.jhash = disk.hash, !.out = disk.out,
                      !.skip = \E i \in 1..from :
                                   i \in checked \ blind /\ mem[i] # c.img]
           /\ IF head
              THEN /\ disk' = disk
                   /\ jw' = [IdleWriter EXCEPT !.before = disk,
                             !.hasBefore = TRUE]
              ELSE /\ disk' = next
                   /\ jw' = IdleWriter
    /\ runs' = runs + 1
    /\ touched' = FALSE
    /\ helper' = FALSE
    /\ hold' = FALSE
    /\ UNCHANGED <<prot, wireOut, head, stampKept, mem, file, sess, edits,
                   atHandWrong, ecu, soiled, checked, blind>>

JournalPost ==
    /\ Working
    /\ run.at # "done"
    /\ ~run.asked
    /\ Writable
    /\ Due
    /\ jw' = [jw EXCEPT !.pend = [run.next EXCEPT !.w = run.base + run.done],
              !.busy = TRUE]
    /\ run' = [run EXCEPT !.due = FALSE, !.posted = TRUE]
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, sess, hold, runs, edits,
                   atHandWrong, touched>>

JournalFailStop ==
    /\ Working
    /\ run.at # "done"
    /\ ~run.asked
    /\ jw.busy
    /\ jw.failed
    /\ ~run.floor
    /\ run' = Stop(run, "file")
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, sess, hold, jw, runs,
                   edits,
                   atHandWrong, touched>>

Flush ==
    /\ jw.busy
    /\ ~jw.failed
    /\ \/ /\ disk' = jw.pend
          /\ jw' = [jw EXCEPT !.busy = FALSE]
       \/ /\ JournalCanFail
          /\ jw' = [jw EXCEPT !.failed = TRUE]
          /\ UNCHANGED disk
    /\ UNCHANGED <<mapped, head, stampKept, mem, file, sess, hold, run, runs, edits,
                   atHandWrong, touched>>

WriteClass == {"hdl", "hstart", "erase", "open", "block"}
WrongMap == ecu.truth = "unlisted" /\ run.at \in WriteClass

Offer ==
    /\ Working
    /\ run.at # "done"
    /\ ~run.asked
    /\ Writable
    /\ ~Due
    /\ IF Moves /\ run.gate = "canceled"
       THEN run' = Stop(run, "canceled")
       ELSE LET passed == [run EXCEPT !.gate = IF Moves THEN "passed" ELSE @]
            IN \/ run' = [passed EXCEPT !.asked = TRUE, !.waits = 0,
                                       !.sent = @ \/ Moves]
               \/ ~Clean /\ run' = Stop(passed, "fail")
    /\ wireOut' = (wireOut \/ (run.out /\ Moves))
    /\ prot' = IF (run.out /\ run.at = "erase") \/ WrongMap THEN "E"
               ELSE prot
    /\ UNCHANGED <<head, stampKept, mem, disk, file, sess, hold, jw, runs,
                   edits,
                   atHandWrong, touched, helper, ecu, soiled, checked,
                   blind>>

Cancelled(r) ==
    IF r.canceled /\ r.at # "done" THEN Stop(r, "canceled") ELSE r

IdSettles(t) ==
    IF ecu.answers THEN ecu.truth = "listed"
    ELSE ecu.source = "label" /\ t = "listed"

Positive ==
    LET s == Cur
        r == [run EXCEPT !.asked = FALSE, !.floor = @ \/ Moves]
    IN CASE run.at = "id" ->
              /\ mem' = mem
              /\ \E t \in IF Clean THEN Typed \ {None} ELSE Typed :
                  run' = IF IdSettles(t)
                         THEN Cancelled([r EXCEPT !.at = "hdl", !.typed = t,
                                         !.id = IF ecu.answers THEN "read"
                                                ELSE "confirmed",
                                         !.next = [@ EXCEPT
                                                   !.conf = ~ecu.answers]])
                         ELSE Stop(r, "unmatched")
         [] run.at = "hdl" ->
              /\ mem' = mem
              /\ run' = Cancelled([r EXCEPT !.at = "hstart"])
         [] run.at = "hstart" ->
              /\ mem' = mem
              /\ run' = Cancelled([r EXCEPT
                        !.at = IF run.chosen = 0 THEN "check" ELSE "erase"])
         [] run.at = "erase" ->
              /\ helper
              /\ mem' = [mem EXCEPT ![s] = "E"]
              /\ run' = Cancelled([r EXCEPT !.at = "open", !.erased = TRUE])
         [] run.at = "open" ->
              /\ helper
              /\ mem' = mem
              /\ run' = Cancelled([r EXCEPT !.at = "block"])
         [] run.at = "block" ->
              /\ helper
              /\ \E v \in IF Faulty THEN {run.img, "W"} ELSE {run.img} :
                     mem' = [mem EXCEPT ![s] = v]
              /\ run' = Cancelled([r EXCEPT !.at = "exit", !.wrote = TRUE])
         [] run.at = "exit" ->
              /\ mem' = mem
              /\ run' = Cancelled([r EXCEPT !.done = @ + 1, !.due = TRUE,
                        !.at = IF run.done + 1 < run.chosen THEN "erase"
                               ELSE "check"])
         [] OTHER ->
              /\ mem' = mem
              /\ run' = Stop(r, IF Whole(mem, run.img) THEN "written"
                                ELSE "check_failed")

Silent ==
    LET s == Cur
        r == [run EXCEPT !.floor = @ \/ Moves]
        why == IF run.canceled THEN "canceled" ELSE "fail"
    IN /\ run' = Stop(r, why)
       /\ CASE run.at = "erase" ->
                 mem' \in {mem, [mem EXCEPT ![s] = "E"]}
            [] run.at = "block" ->
                 mem' \in {mem, [mem EXCEPT ![s] = "P"],
                           [mem EXCEPT ![s] = run.img]}
            [] OTHER -> mem' = mem

Answer ==
    /\ Working
    /\ run.asked
    /\ \/ /\ Positive
          /\ helper' = (helper \/ run.at = "hstart")
       \/ /\ run.at \in {"erase", "open", "block"}
          /\ ~helper
          /\ run' = Stop(run, IF run.canceled THEN "canceled" ELSE "fail")
          /\ mem' = mem
          /\ helper' = helper
       \/ /\ ~Clean
          /\ run' = Stop(run, IF run.canceled THEN "canceled" ELSE "fail")
          /\ mem' \in IF run.at = "erase" THEN {mem, [mem EXCEPT ![Cur] = "E"]}
                      ELSE {mem}
          /\ helper' = helper
       \/ /\ run.waits < MaxPending
          /\ run' = [run EXCEPT !.waits = @ + 1, !.floor = @ \/ Moves]
          /\ mem' = IF run.at = "erase" /\ helper
                    THEN [mem EXCEPT ![Cur] = "E"] ELSE mem
          /\ helper' = helper
       \/ ~Clean /\ Silent /\ helper' = helper
    /\ touched' = (touched \/ mem' # mem)
    /\ soiled' = (soiled \/ (Foreign /\ mem' # mem))
    /\ LET judged == run.at = "check" /\ run'.result \in {"written",
                                                         "check_failed"}
       IN /\ checked' = IF judged THEN Sectors ELSE Kept(mem')
          /\ blind' = IF judged THEN IF jw.failed THEN Sectors ELSE {}
                      ELSE blind \cap Kept(mem')
    /\ UNCHANGED <<prot, wireOut, head, stampKept, disk, file, sess, hold, jw,
                   runs, edits, atHandWrong, ecu>>

Cancel ==
    /\ Working
    /\ ~Clean
    /\ run.at # "done"
    /\ run.gate = "open"
    /\ LET r == [run EXCEPT !.gate = "canceled"]
       IN run' = IF run.asked THEN [r EXCEPT !.canceled = TRUE]
                 ELSE Stop(r, "canceled")
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, sess, hold, jw, runs,
                   edits,
                   atHandWrong, touched>>

Held == ~Written /\ (run.floor \/ run.sent \/ run.rec)

Finish ==
    /\ Working
    /\ run.at = "done"
    /\ ~run.asked
    /\ jw' = IF ~Held
             THEN [jw EXCEPT !.busy = TRUE,
                   !.pend = [run.next EXCEPT
                             !.st = IF Written THEN "done" ELSE "ready",
                             !.w = run.base + run.done]]
             ELSE IF GoesBack /\ head /\ jw.hasBefore /\ run.posted
             THEN [jw EXCEPT !.pend = jw.before, !.busy = TRUE]
             ELSE jw
    /\ run' = [run EXCEPT !.ph = "finish", !.posted = @ \/ ~Held]
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, sess, hold, runs, edits,
                   atHandWrong, touched>>

FinishEnd ==
    /\ sess = "open"
    /\ run.ph = "finish"
    /\ (~jw.busy \/ jw.failed)
    /\ run' = Ended(CASE Written -> WrittenEnd
                      [] run.floor \/ run.sent ->
                           IF run.result = "check_failed"
                           THEN "CHECKFAIL" ELSE "NEEDED"
                      [] OTHER -> "NOTHING")
    /\ hold' = IF Held THEN TRUE ELSE IF run.rec THEN FALSE ELSE hold
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, file, sess, jw, runs, edits,
                   atHandWrong, touched>>

EditFile ==
    /\ edits < MaxEdits
    /\ \E x \in (Img \cup {"gone"}) \ {file.img} :
        file' = [img |-> x, stamp |-> file.stamp + 1]
    /\ edits' = edits + 1
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, sess, hold, run, jw, runs,
                   atHandWrong,
                   touched>>

SameStampEdit ==
    /\ stampKept
    /\ edits < MaxEdits
    /\ file.img # "gone"
    /\ \E x \in Img \ {file.img} : file' = [file EXCEPT !.img = x]
    /\ edits' = edits + 1
    /\ UNCHANGED <<mapped, head, stampKept, mem, disk, sess, hold, run, jw, runs,
                   atHandWrong,
                   touched>>

RefuseOutside ==
    /\ sess = "open"
    /\ run.ph \in {"idle", "ended"}
    /\ disk.st = "writing"
    /\ runs < MaxRuns
    /\ ~InMap(disk)
    /\ run' = Ended("OUTSIDE")
    /\ runs' = runs + 1
    /\ UNCHANGED <<head, stampKept, mem, disk, file, sess, hold, jw, edits,
                   atHandWrong, touched, mapped>>

PlanChanged ==
    /\ RogueJournal
    /\ disk.st = "writing"
    /\ ~disk.out
    /\ ~Live
    /\ disk' = [disk EXCEPT !.out = TRUE]
    /\ UNCHANGED <<head, stampKept, mem, file, sess, hold, run, jw, runs,
                   edits, atHandWrong, touched, mapped>>

Worker ==
    JournalPost \/ JournalFailStop \/ Flush \/ Offer \/ Answer \/ Finish
    \/ FinishEnd

Next ==
    \/ Connect \/ Close \/ StartFlash \/ StartRecovery \/ StartForeign
    \/ Worker
    \/ Cancel \/ EditFile \/ SameStampEdit
    \/ RefuseOutside \/ PlanChanged

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ WF_vars(JournalPost) /\ WF_vars(JournalFailStop) /\ WF_vars(Flush)
    /\ WF_vars(Offer) /\ WF_vars(Answer) /\ WF_vars(Finish)
    /\ WF_vars(FinishEnd)

FileAtHandAdvisory == ~stampKept => ~atHandWrong

WritesJournaledFile ==
    (run.ph = "run" /\ run.hand /\ run.asked
     /\ run.at \in {"erase", "open", "block"})
        => run.img = run.jhash

EndsTellTruth ==
    run.ph = "ended" =>
        /\ run.end \in {"WRITTEN", "RECOVERED"} => Whole(mem, run.img)
        /\ run.end = "NOTHING" => ~touched /\ ~run.erased /\ ~run.wrote

SendsJournaledImages ==
    (run.ph = "run" /\ run.asked /\ run.at \in {"erase", "open", "block"})
        => disk.st = "writing" /\ disk.img = run.img

JournalCoversPartWrite ==
    /\ (~Settled(mem) /\ (soiled \/ ~Foreign)) => disk.st = "writing"
    /\ disk.st = "writing" =>
           \A i \in 1..disk.w :
               \/ mem[i] = disk.img
               \/ mem[i] = "W" /\ (i \notin checked \/ i \in blind
                                   \/ disk.w = N)

ResumeSkipsNoCheckedSector == ~run.skip

WrittenEndsDone ==
    (run.ph = "ended" /\ run.end \in {"WRITTEN", "RECOVERED"})
        => disk.st # "writing" \/ run.jfail

CancelBeforeFloor == run.result = "canceled" => ~run.sent

\* ECUIO_OPERATION_CHECK_PAST_FLOOR (core_operation.cpp
\* ecuio_session_get_operation, operation_session.h refuses_cancel): the
\* gate passed and not yet opened again, which request_flash.h flash_finish
\* does once a whole write's journal is flushed. The app, havne-cli and
\* Python hold a close while it is set (or cancel_clean is refused); a
\* close while it is clear strands no module this run began to write.
HoldBit == Live /\ run.gate = "passed"
           /\ ~(FlashWhole /\ (~jw.busy \/ jw.failed))

ClearBitCloseIsClean == (Live /\ ~HoldBit) => (FlashWhole \/ ~PastFloor)

NoProtectedWrite == prot = "O"

IdSettledBeforeWrite ==
    (run.foreign /\ run.ph = "run" /\ run.at \in WriteClass) =>
        \/ run.id = "read" /\ ecu.answers /\ ecu.truth = "listed"
        \/ /\ run.id = "confirmed" /\ ~ecu.answers
           /\ ecu.source = "label" /\ run.typed = "listed"

ProtectedButForLabel ==
    prot # "O" =>
        ~ecu.answers /\ ecu.source = "label" /\ ecu.truth = "unlisted"

NeverLockedOut ==
    (~Settled(mem) /\ sess = "open" /\ ~Live /\ runs < MaxRuns
     /\ file.img # "gone")
        => ENABLED (StartRecovery \/ StartForeign)

WireInMap == ~wireOut

RunsEnd == Live ~> (run.ph = "ended")

RecoveryCompletes ==
    (run.rec /\ Live) ~>
        (run.ph = "ended" /\ (run.end = "RECOVERED" \/ run.jfail))
=============================================================================
