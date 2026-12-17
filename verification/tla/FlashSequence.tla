---------------------------- MODULE FlashSequence ----------------------------
EXTENDS Naturals

CONSTANTS Rogue, MaxRuns, MaxFaults, MaxPending, Layout

\* Action to code (ADR-0068). Start, StartRecovery: core_operation.cpp
\* (flash_journal, flash_recovery_journal) and request_operation.h
\* take_armed. SendSession and Answer of "burst", "10", "27": the
\* functional 10 82 (operation_run.h begin and settle's quiet, judged by no
\* answer: quiet_done, so it is never answered here and its silence
\* moves the run on), then the run's entry and security access, in
\* Entry's order for a flash and a recovery alike; the module takes the
\* burst as a session entry, so it drops its unlock and its helper.
\* Checks: request_flash.h judge_identity with
\* operation_identity.cpp hardware_listed. JournalWrite: request_flash.h
\* flash_step's journal post. SendFlash: operation_flash.h flash_next,
\* then request_flash.h flash_offer through flash_send_ok and
\* flash_gate_pass; a claim reaching Boot is flash_gate_begin's refusal.
\* Answer: operation_flash.h flash_reply and flash_gate_answered.
\* Cancel: core_operation.cpp ecuio_session_operation_cancel_clean, which
\* the plain _cancel calls: refused, nothing stored, from flash_offer's gate
\* passing the first erase until flash_finish marks the write whole.
\* Timeout: flash_silence. Read: the read-back after a passed check
\* (operation_flash.h flash_read_back_taken, flash_verify.h), the plan
\* declaring a read of every sector; CorruptBlock is a block the module
\* takes wrong while its check still passes. A read names the sector its
\* answer is judged against (flash_verify.h builds both), so Rogue draws no
\* read. Finish: request_flash.h flash_finish's journal
\* mark. Leave: flash_finish's held, then own_leave. Deliver: the module
\* (sim_flash.h). Tests: tests/test_flash_sequence.cpp.
\* A flash's helper (the kernel flash): "hdl" and "start" are its download
\* and start, operation_run.h settle and take_helper with
\* operation_kernel_read.h helper_take, held by memory_gate.h wire_ok,
\* whose past_floor withholds a helper 34/36/37 and every start routine
\* once an erase was sent (HelperGate). kern is a plan that carries one;
\* the module (sim_kernel.h) drops it on any session entry, reset or power
\* loss, and answers an erase or a write only while it runs. hclaim is the
\* plan's helper window, held to the map's ram by helper_open_ok;
\* gate.loaded is helper_gate.loaded (a whole download answered 77, void
\* at a 10, an 11 or a new 34, and at run_entered). RAM holds the helper
\* only until a session entry, reset or power loss; a start on RAM that
\* does not hold it runs whatever is there and may write any address. Leave is the
\* plan's leave, request_operation_steps.h own_leave ("functional_reset":
\* a suppressed 11 81, after the check passed or before any erase).
\* The map (ADR-0072): Allowed is memory_map.h sector_in_map, held by
\* flash_gate_begin and gate_erased; "hdl" and "start" are a kernel read's
\* download and start, held by memory_gate.h wire_ok; a "read" stays in
\* the sectors flash_gate_begin allowed (gate_read_back). Layout "split"
\* leaves a boot fragment out of the map, "wide" gives a sector an erase
\* unit it shares with an unlisted byte.
\* The close (request_operation_keyoff.h, ADR-0066): after the leave of
\* any run past its burst and not held (ended_past_burst), "p" is the
\* 10 01 poll, closing_back's wake until the
\* module answers, then keyoff_asking until KeyOffPolls in a row go
\* unanswered after one was heard (any answer resets; a module silent
\* from the first poll is never judged off: it waits for a cancel); then
\* keyoff_clears' "14". The 11 81 may reach the module unanswered
\* (suppressed) or be lost; a module it reached is silent until it
\* restarts. CloseCancel is ecuio_session_operation_cancel_clean at the
\* question, which passes once the write is whole (flash_finish opens the
\* gate again) or the run never passed the gate. ReturnBeside
\* and CodesBeside are what a run past its burst sends the modules beside
\* after its leave (request_operation_closing_modules.h closing_return,
\* request_operation_codes.h codes_after); a held run sends nothing after
\* its leave, to its module or to them.

None == 9
Addr == 0..5
BootDecl == {0}
Boot == IF Layout = "split" THEN {0, 2} ELSE BootDecl
FlashRanges == {4, 5}
RamRanges == {3}
HelperRam == {3}
HClaims == IF Rogue THEN {0, 3, 4} ELSE HelperRam
StartIds == {"go"}
UnitOf(a) == IF Layout = "wide" /\ a \in {2, 4} THEN {2, 4} ELSE {a}
Allowed(a) == UnitOf(a) \subseteq FlashRanges
Units == <<4, 5>>
SectorUnits == {4, 5}
Width == 3
Widths == {2, 3}
Blocks == 2
KeyOffPolls == 3
CloseStages == {"wake", "ask", "clear"}
Field(a, w) == a % (2 ^ w)

NoReq == [svc |-> "none", target |-> 0, field |-> 0, w |-> Width, ctr |-> 0,
          id |-> "none"]
NoWire == [st |-> "none", q |-> NoReq, pos |-> FALSE, pass |-> FALSE]
IdleRun == [ph |-> "idle", rec |-> FALSE, i |-> 1, ctr |-> 0,
            canceled |-> FALSE, result |-> "none", sentErase |-> FALSE,
            burst |-> FALSE, beside |-> {},
            chk |-> FALSE, claim |-> SectorUnits, hclaim |-> 3, pend |-> 0]
OpenGate == [erased |-> None, open |-> FALSE, acked |-> 0, checked |-> FALSE,
             loaded |-> FALSE]
IdleClose == [heard |-> FALSE, silent |-> 0, off |-> FALSE]

VARIABLES mod, run, gate, wire, disk, faults, runs,
          eraseOk, blockOk, resetOk, hw, bootIdent, jmatch, sent, kern, late,
          key, cls, seen

vars == <<mod, run, gate, wire, disk, faults, runs,
          eraseOk, blockOk, resetOk, hw, bootIdent, jmatch, sent, kern, late,
          key, cls, seen>>
fixed == <<hw, bootIdent, kern>>
closed == <<key, cls, seen>>
hist == <<eraseOk, blockOk, resetOk, sent, late>>

BootIntact == \A b \in Boot : mod.mem[b] = "old"
ModuleWhole == mod.passed /\ \A s \in SectorUnits : mod.mem[s] = "new"
ModuleUntouched == \A s \in SectorUnits : mod.mem[s] = "old"
Active == run.ph \notin {"idle", "ended"}
Busy == run.ph \notin {"idle", "ended", "finish", "leave"} \cup CloseStages
Held == run.result # "written" /\ (run.sentErase \/ run.rec)
End(r) == [run EXCEPT !.ph = "finish", !.result = r]
Claims == IF Rogue THEN {SectorUnits} \cup
                         {SectorUnits \cup {a} : a \in Addr \ SectorUnits}
          ELSE {SectorUnits}

Init ==
    /\ mod = [sess |-> "def", unl |-> FALSE, mem |-> [a \in Addr |-> "old"],
              win |-> None, got |-> 0, passed |-> TRUE, helper |-> FALSE,
              rst |-> FALSE]
    /\ run = IdleRun
    /\ gate = OpenGate
    /\ wire = NoWire
    /\ disk = "none"
    /\ faults = 0
    /\ runs = 0
    /\ eraseOk = TRUE /\ blockOk = TRUE /\ resetOk = TRUE
    /\ hw \in {"listed", "other"}
    /\ bootIdent \in BOOLEAN
    /\ jmatch = FALSE
    /\ sent = {}
    /\ kern \in BOOLEAN
    /\ late = FALSE
    /\ key = "on"
    /\ cls = IdleClose
    /\ seen = [tail |-> 0, heard |-> FALSE, clearOk |-> TRUE, quietOk |-> TRUE]

Entry(rec) == <<"burst", "enter", "unlock", "checks">>

EntryNext ==
    LET e == Entry(run.rec)
    IN e[(CHOOSE i \in 1..3 : e[i] = run.ph) + 1]

Begin(rec) ==
    /\ run.ph \in {"idle", "ended"}
    /\ wire.st = "none"
    /\ rec \/ runs < MaxRuns
    /\ \E c \in Claims, h \in HClaims :
           run' = [IdleRun EXCEPT !.ph = Entry(rec)[1], !.rec = rec,
                                  !.claim = c, !.hclaim = h]
    /\ gate' = OpenGate
    /\ runs' = IF rec THEN runs ELSE runs + 1
    /\ key' = "on"
    /\ cls' = IdleClose
    /\ seen' = [seen EXCEPT !.tail = 0, !.heard = FALSE]
    /\ UNCHANGED <<fixed, jmatch, mod, wire, disk, faults, hist>>

Start == disk # "writing" /\ Begin(FALSE)

StartRecovery == disk = "writing" /\ Begin(TRUE)

Request(svc) == [NoReq EXCEPT !.svc = svc]

SendSession ==
    /\ run.ph \in {"burst", "enter", "unlock"}
    /\ wire.st = "none"
    /\ ~run.canceled
    /\ wire' = [NoWire EXCEPT !.st = "req",
                   !.q = Request(CASE run.ph = "burst" -> "burst"
                                   [] run.ph = "enter" -> "10"
                                   [] OTHER -> "27")]
    /\ run' = [run EXCEPT !.burst = @ \/ run.ph = "burst"]
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, disk, faults, runs, hist>>

HardwareMatched ==
    IF run.rec /\ ~bootIdent THEN jmatch ELSE hw = "listed"

Checks ==
    /\ run.ph = "checks"
    /\ ~run.canceled
    /\ IF HardwareMatched
       THEN \/ run' = [run EXCEPT !.ph = "journal", !.chk = TRUE]
               /\ faults' = faults /\ ~kern
            \/ run' = [run EXCEPT !.ph = "helper", !.chk = TRUE]
               /\ faults' = faults /\ kern
            \/ faults < MaxFaults /\ run' = End("fail")
               /\ faults' = faults + 1
       ELSE run' = End("unmatched") /\ faults' = faults
    /\ UNCHANGED <<mod, gate, wire, disk, runs, hist, fixed, closed, jmatch>>

JournalWrite ==
    /\ run.ph = "journal"
    /\ ~run.canceled
    /\ \/ /\ disk' = "writing" /\ run' = [run EXCEPT !.ph = "erase"]
          /\ jmatch' = (jmatch \/ ~run.rec)
          /\ faults' = faults
       \/ /\ faults < MaxFaults /\ disk' = disk /\ run' = End("fail")
          /\ faults' = faults + 1 /\ jmatch' = jmatch
    /\ UNCHANGED <<mod, gate, wire, runs, hist, fixed, closed>>

Targets == IF Rogue THEN Addr ELSE {Units[run.i]}
Ws == IF Rogue THEN Widths ELSE {Width}
Counters == IF Rogue THEN {run.ctr + 1, run.ctr + 2} ELSE {run.ctr + 1}

Spans(svc) ==
    {[svc |-> svc, target |-> t, field |-> Field(t, w), w |-> w, ctr |-> 0,
      id |-> "none"] :
     t \in Targets, w \in Ws}

Ids == IF Rogue THEN {"go", "erase"} ELSE {"go"}

Late == IF Rogue
        THEN {[NoReq EXCEPT !.svc = "hdl", !.target = 3, !.field = 3],
              [NoReq EXCEPT !.svc = "start", !.id = "go"]}
        ELSE {}

Candidates ==
    CASE run.ph = "helper" ->
            {[NoReq EXCEPT !.svc = "hdl", !.target = t, !.field = t] :
             t \in IF Rogue THEN Addr ELSE {run.hclaim}}
            \cup (IF Rogue THEN {[NoReq EXCEPT !.svc = "start", !.id = "go"]}
                  ELSE {})
      [] run.ph = "hstart" ->
            {[NoReq EXCEPT !.svc = "start", !.id = i] : i \in Ids}
      [] run.ph = "erase" -> Spans("erase") \cup Late
      [] run.ph = "open" -> Spans("open") \cup Late
      [] run.ph = "block" ->
            {[NoReq EXCEPT !.svc = "block", !.target = Units[run.i],
                           !.field = Units[run.i], !.ctr = c] : c \in Counters}
            \cup Late
      [] run.ph = "exit" -> {Request("exit")} \cup Late
      [] run.ph = "verify" ->
            {[NoReq EXCEPT !.svc = "read", !.target = Units[run.i],
                           !.field = Units[run.i]]} \cup Late
      [] OTHER -> {Request("check")} \cup Late

HelperGate == ~run.sentErase

GatePass(q) ==
    CASE q.svc = "hdl" ->
            q.field = run.hclaim /\ q.field \in RamRanges /\ HelperGate
      [] q.svc = "start" -> q.id \in StartIds /\ HelperGate /\ gate.loaded
      [] q.svc = "erase" ->
            /\ q.w = Width /\ q.field \in run.claim /\ Allowed(q.field)
            /\ ~gate.open
      [] q.svc = "open" -> q.w = Width /\ q.field = gate.erased /\ ~gate.open
      [] q.svc = "block" ->
            gate.open /\ q.ctr = gate.acked + 1 /\ q.ctr <= Blocks
      [] q.svc = "exit" -> gate.open /\ gate.acked = Blocks
      [] q.svc = "check" -> ~gate.open /\ ~gate.checked
      [] q.svc = "read" -> gate.checked /\ q.field \in run.claim
      [] OTHER -> FALSE

SendFlash ==
    /\ run.ph \in {"helper", "hstart", "erase", "open", "block", "exit",
                   "check", "verify"}
    /\ wire.st = "none"
    /\ ~run.canceled
    /\ \E q \in Candidates :
           IF GatePass(q)
           THEN /\ wire' = [NoWire EXCEPT !.st = "req", !.q = q]
                /\ run' = [run EXCEPT !.sentErase = @ \/ q.svc = "erase"]
                /\ eraseOk' = (eraseOk /\ (q.svc = "erase" =>
                                   /\ run.chk /\ disk = "writing"
                                   /\ hw = "listed"))
                /\ blockOk' = (blockOk /\ (q.svc = "block" =>
                                   q.ctr = run.ctr + 1))
                /\ sent' = sent \cup
                       (IF q.svc \in {"erase", "hdl", "start", "read"}
                        THEN {[svc |-> q.svc, field |-> q.field, id |-> q.id]}
                        ELSE {})
                /\ late' = (late \/ (run.sentErase /\ q.svc \in {"hdl", "start"}))
           ELSE /\ run' = End("outside")
                /\ UNCHANGED <<fixed, closed, jmatch, wire, eraseOk, blockOk, sent, late>>
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, disk, faults, runs, resetOk>>

Reply(m, pos, pass) ==
    /\ mod' = m
    /\ wire' = [wire EXCEPT !.st = "rep", !.pos = pos, !.pass = pass]

Ready == mod.sess = "prog" /\ mod.unl /\ mod.win = None
RamLost(m) == [m EXCEPT !.mem = [a \in Addr |->
                                    IF a \in RamRanges THEN "old"
                                    ELSE m.mem[a]]]
HelperRuns == ~kern \/ mod.helper

DeliverErase ==
    /\ wire.st = "req"
    /\ wire.q.svc = "erase"
    /\ LET f == wire.q.field
           erased == [mod EXCEPT !.mem = [a \in Addr |->
                                     IF a \in UnitOf(f) THEN "erased"
                                     ELSE mod.mem[a]],
                                 !.passed = FALSE]
       IN IF Ready /\ HelperRuns
          THEN \/ Reply(erased, TRUE, FALSE) /\ faults' = faults
               \/ /\ faults < MaxFaults
                  /\ faults' = faults + 1
                  /\ \E did \in BOOLEAN :
                         Reply(IF did THEN erased ELSE mod, FALSE, FALSE)
          ELSE Reply(mod, FALSE, FALSE) /\ faults' = faults
    /\ UNCHANGED <<fixed, closed, jmatch, run, gate, disk, runs, hist>>

DeliverOther ==
    /\ wire.st = "req"
    /\ wire.q.svc # "erase"
    /\ LET q == wire.q IN
       CASE q.svc = "burst" ->
              /\ wire' = [wire EXCEPT !.st = "lost"]
              /\ mod' = IF BootIntact
                        THEN [RamLost(mod) EXCEPT !.sess = "prog", !.unl = FALSE,
                                                  !.win = None, !.got = 0,
                                                  !.helper = FALSE]
                        ELSE mod
         [] q.svc = "10" ->
              IF BootIntact
              THEN Reply([RamLost(mod) EXCEPT !.sess = "prog", !.unl = FALSE,
                                              !.win = None, !.got = 0,
                                              !.helper = FALSE], TRUE, FALSE)
              ELSE wire' = [wire EXCEPT !.st = "lost"] /\ mod' = mod
         [] q.svc = "hdl" ->
              IF mod.sess = "prog" /\ mod.unl
              THEN Reply([mod EXCEPT !.mem[q.field] = "helper"], TRUE, FALSE)
              ELSE Reply(mod, FALSE, FALSE)
         [] q.svc = "start" /\ q.id = "erase" ->
              \E a \in Addr :
                  Reply([mod EXCEPT !.mem[a] = "erased", !.passed = FALSE],
                        TRUE, FALSE)
         [] q.svc = "start" /\ q.id # "erase" ->
              IF ~(mod.sess = "prog" /\ mod.unl)
              THEN Reply(mod, FALSE, FALSE)
              ELSE IF \A r \in HelperRam : mod.mem[r] = "helper"
              THEN Reply([mod EXCEPT !.helper = TRUE], TRUE, FALSE)
              ELSE \E a \in Addr :
                       Reply([mod EXCEPT !.mem[a] = "erased", !.passed = FALSE],
                             TRUE, FALSE)
         [] q.svc = "27" ->
              Reply([mod EXCEPT !.unl = (mod.sess = "prog")],
                    mod.sess = "prog", FALSE)
         [] q.svc = "open" ->
              IF Ready /\ HelperRuns /\ mod.mem[q.field] = "erased"
              THEN Reply([mod EXCEPT !.win = q.field, !.got = 0], TRUE, FALSE)
              ELSE Reply(mod, FALSE, FALSE)
         [] q.svc = "block" ->
              IF mod.win # None /\ HelperRuns /\ q.ctr = mod.got + 1
              THEN Reply([mod EXCEPT !.got = @ + 1,
                             !.mem[mod.win] = IF mod.mem[mod.win] = "bad"
                                              THEN "bad"
                                              ELSE IF mod.got + 1 = Blocks
                                              THEN "new" ELSE "part"],
                         TRUE, FALSE)
              ELSE Reply(mod, FALSE, FALSE)
         [] q.svc = "exit" ->
              IF mod.win # None /\ mod.got = Blocks
              THEN Reply([mod EXCEPT !.win = None], TRUE, FALSE)
              ELSE Reply(mod, FALSE, FALSE)
         [] q.svc = "check" ->
              LET ok == \A s \in SectorUnits : mod.mem[s] \in {"new", "bad"}
              IN Reply([mod EXCEPT !.passed = ok], TRUE, ok)
         [] q.svc = "read" ->
              Reply(mod, Ready, mod.mem[q.field] = "new")
         [] q.svc = "p" ->
              IF key = "on" /\ ~mod.rst
              THEN Reply([RamLost(mod) EXCEPT !.sess = "def", !.unl = FALSE,
                                              !.win = None, !.helper = FALSE],
                         TRUE, FALSE)
              ELSE wire' = [wire EXCEPT !.st = "lost"] /\ mod' = mod
         [] q.svc = "14" ->
              \/ Reply(mod, TRUE, FALSE)
              \/ wire' = [wire EXCEPT !.st = "lost"] /\ mod' = mod
         [] OTHER ->
              LET m == [RamLost(mod) EXCEPT !.sess = "def", !.unl = FALSE,
                                            !.win = None, !.helper = FALSE,
                                            !.rst = TRUE]
              IN \/ Reply(m, TRUE, FALSE)
                 \/ wire' = [wire EXCEPT !.st = "lost"] /\ mod' = m
    /\ UNCHANGED <<fixed, closed, jmatch, run, gate, disk, faults, runs, hist>>

Deliver == DeliverErase \/ DeliverOther

CorruptBlock ==
    /\ faults < MaxFaults
    /\ wire.st = "req"
    /\ wire.q.svc = "block"
    /\ mod.win # None
    /\ wire.q.ctr = mod.got + 1
    /\ faults' = faults + 1
    /\ Reply([mod EXCEPT !.got = @ + 1, !.mem[mod.win] = "bad"], TRUE, FALSE)
    /\ UNCHANGED <<fixed, closed, jmatch, run, gate, disk, runs, hist>>

Advance(q) ==
    CASE q.svc \in {"10", "27"} -> [run EXCEPT !.ph = EntryNext]
      [] q.svc = "hdl" -> [run EXCEPT !.ph = "hstart"]
      [] q.svc = "start" -> [run EXCEPT !.ph = "journal"]
      [] q.svc = "erase" -> [run EXCEPT !.ph = "open"]
      [] q.svc = "open" -> [run EXCEPT !.ph = "block", !.ctr = 0]
      [] q.svc = "block" ->
            [run EXCEPT !.ctr = q.ctr,
                        !.ph = IF q.ctr = Blocks THEN "exit" ELSE "block"]
      [] q.svc = "exit" ->
            IF run.i < 2
            THEN [run EXCEPT !.ph = "erase", !.i = @ + 1]
            ELSE [run EXCEPT !.ph = "check"]
      [] q.svc = "check" ->
            IF wire.pass THEN [run EXCEPT !.ph = "verify", !.i = 1]
            ELSE End("checkfail")
      [] q.svc = "read" ->
            IF ~wire.pass THEN End("fail")
            ELSE IF run.i < 2 THEN [run EXCEPT !.i = @ + 1]
            ELSE End("written")
      [] OTHER -> [run EXCEPT !.ph = "ended"]

GateAnswered(q) ==
    CASE q.svc = "erase" -> [gate EXCEPT !.erased = q.field]
      [] q.svc = "hdl" -> [gate EXCEPT !.loaded = TRUE]
      [] q.svc = "10" -> [gate EXCEPT !.loaded = FALSE]
      [] q.svc = "open" -> [gate EXCEPT !.open = TRUE, !.acked = 0]
      [] q.svc = "block" -> [gate EXCEPT !.acked = @ + 1]
      [] q.svc = "exit" -> [gate EXCEPT !.open = FALSE, !.erased = None]
      [] q.svc = "check" -> [gate EXCEPT !.checked = TRUE]
      [] OTHER -> gate

Closes == run.burst /\ ~Held

Left == [run EXCEPT !.ph = IF Closes THEN "wake" ELSE "ended"]

CloseSvc == {"p", "14"}

Answer ==
    /\ wire.st = "rep"
    /\ wire.q.svc \notin CloseSvc
    /\ wire' = NoWire
    /\ LET q == wire.q
           r == IF q.svc = "11" THEN Left
                ELSE IF wire.pos THEN Advance(q)
                ELSE End("fail")
       IN /\ gate' = IF wire.pos THEN GateAnswered(q) ELSE gate
          /\ run' = IF run.canceled /\
                       r.ph \notin {"finish", "ended"} \cup CloseStages
                    THEN [r EXCEPT !.ph = "finish", !.result = "canceled"]
                    ELSE r
    /\ UNCHANGED <<fixed, closed, jmatch, mod, disk, faults, runs, hist>>

Timeout ==
    /\ wire.st = "lost"
    /\ wire.q.svc \notin CloseSvc
    /\ wire' = NoWire
    /\ run' = CASE wire.q.svc = "11" -> Left
                 [] wire.q.svc = "burst" /\ ~run.canceled ->
                      [run EXCEPT !.ph = EntryNext]
                 [] OTHER -> End(IF run.canceled THEN "canceled" ELSE "fail")
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, disk, faults, runs, hist>>

Finish ==
    /\ run.ph = "finish"
    /\ wire.st = "none"
    /\ disk' = CASE run.result = "written" -> "done"
                 [] ~run.sentErase /\ ~run.rec /\ disk = "writing" -> "none"
                 [] OTHER -> disk
    /\ jmatch' = (jmatch /\ disk' = "writing")
    /\ run' = [run EXCEPT !.ph = "leave"]
    /\ UNCHANGED <<mod, gate, wire, faults, runs, hist, fixed, closed>>

Leave ==
    /\ run.ph = "leave"
    /\ wire.st = "none"
    /\ IF ~Held
       THEN /\ wire' = [NoWire EXCEPT !.st = "req", !.q = Request("11")]
            /\ resetOk' = (resetOk /\ (ModuleWhole \/ ModuleUntouched))
            /\ run' = run
       ELSE /\ run' = [run EXCEPT !.ph = "ended"]
            /\ UNCHANGED <<fixed, closed, jmatch, wire, resetOk>>
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, disk, faults, runs, eraseOk, blockOk,
                   sent, late>>

Fault(w2, m2) ==
    /\ faults < MaxFaults
    /\ Active
    /\ faults' = faults + 1
    /\ wire' = w2
    /\ mod' = m2
    /\ UNCHANGED <<fixed, closed, jmatch, run, gate, disk, runs, hist>>

Lost == IF wire.st \in {"req", "rep"} THEN [wire EXCEPT !.st = "lost"]
        ELSE wire

PowerLoss ==
    Fault(Lost, [RamLost(mod) EXCEPT !.sess = "def", !.unl = FALSE,
                                     !.win = None, !.got = 0, !.helper = FALSE])

Drop == wire.st \in {"req", "rep"} /\ Fault(Lost, mod)

Wrong == wire.st = "rep" /\ Fault([wire EXCEPT !.pos = FALSE], mod)

CheckFails ==
    /\ wire.st = "req"
    /\ wire.q.svc = "check"
    /\ faults < MaxFaults
    /\ faults' = faults + 1
    /\ Reply([mod EXCEPT !.passed = FALSE], TRUE, FALSE)
    /\ UNCHANGED <<fixed, closed, jmatch, run, gate, disk, runs, hist>>

Pending ==
    /\ wire.st = "req"
    /\ run.pend < MaxPending
    /\ run' = [run EXCEPT !.pend = @ + 1]
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, wire, disk, faults, runs, hist>>

Cancel ==
    /\ Busy
    /\ ~run.sentErase
    /\ ~run.canceled
    /\ faults < MaxFaults
    /\ faults' = faults + 1
    /\ run' = IF wire.st = "none"
              THEN [End("canceled") EXCEPT !.canceled = TRUE]
              ELSE [run EXCEPT !.canceled = TRUE]
    /\ UNCHANGED <<fixed, closed, jmatch, mod, gate, wire, disk, runs, hist>>

Kept == <<fixed, jmatch, gate, disk, faults, runs, hist>>

CloseAsk ==
    /\ run.ph \in {"wake", "ask"}
    /\ wire.st = "none"
    /\ wire' = [NoWire EXCEPT !.st = "req", !.q = Request("p")]
    /\ seen' = [seen EXCEPT !.quietOk = @ /\ ~Held /\ Closes]
    /\ UNCHANGED <<Kept, mod, run, key, cls>>

CloseHeard ==
    /\ wire.st = "rep"
    /\ wire.q.svc = "p"
    /\ wire' = NoWire
    /\ run' = [run EXCEPT !.ph = "ask"]
    /\ IF run.ph = "ask"
       THEN /\ cls' = [cls EXCEPT !.heard = TRUE, !.silent = 0]
            /\ seen' = [seen EXCEPT !.heard = TRUE, !.tail = 0]
       ELSE UNCHANGED <<cls, seen>>
    /\ UNCHANGED <<Kept, mod, key>>

CloseUnheard ==
    /\ wire.st = "lost"
    /\ wire.q.svc = "p"
    /\ wire' = NoWire
    /\ seen' = IF run.ph = "ask" /\ seen.tail < KeyOffPolls
                THEN [seen EXCEPT !.tail = @ + 1] ELSE seen
    /\ IF run.ph = "ask" /\ cls.heard
       THEN LET n == cls.silent + 1 IN
            /\ cls' = [cls EXCEPT !.silent = n, !.off = n >= KeyOffPolls]
            /\ run' = IF n >= KeyOffPolls THEN [run EXCEPT !.ph = "clear"]
                      ELSE run
       ELSE UNCHANGED <<cls, run>>
    /\ UNCHANGED <<Kept, mod, key>>

ClearSend ==
    /\ run.ph = "clear"
    /\ wire.st = "none"
    /\ wire' = [NoWire EXCEPT !.st = "req", !.q = Request("14")]
    /\ seen' = [seen EXCEPT !.clearOk = @ /\ cls.off /\ ~Held /\ Closes,
                            !.quietOk = @ /\ ~Held /\ Closes]
    /\ UNCHANGED <<Kept, mod, run, key, cls>>

ClearDone ==
    /\ wire.st \in {"rep", "lost"}
    /\ wire.q.svc = "14"
    /\ wire' = NoWire
    /\ run' = [run EXCEPT !.ph = "ended"]
    /\ UNCHANGED <<Kept, mod, key, cls, seen>>

KeyOff ==
    /\ run.ph \in {"wake", "ask"}
    /\ key = "on"
    /\ key' = "off"
    /\ UNCHANGED <<Kept, mod, run, wire, cls, seen>>

CloseCancel ==
    /\ run.ph \in {"wake", "ask"}
    /\ wire.st = "none"
    /\ run' = [run EXCEPT !.ph = "ended"]
    /\ UNCHANGED <<Kept, mod, wire, key, cls, seen>>

BesideStep(what) ==
    /\ run.ph \in CloseStages \cup {"ended"}
    /\ run.burst
    /\ what \notin run.beside
    /\ ~Held
    /\ run' = [run EXCEPT !.beside = @ \cup {what}]
    /\ seen' = [seen EXCEPT !.quietOk = @ /\ ~Held]
    /\ UNCHANGED <<Kept, mod, wire, key, cls>>

ReturnBeside == BesideStep("return")

CodesBeside == BesideStep("codes")

Restarted ==
    /\ mod.rst
    /\ key = "on"
    /\ mod' = [mod EXCEPT !.rst = FALSE]
    /\ UNCHANGED <<Kept, run, wire, key, cls, seen>>

Closing == CloseAsk \/ CloseHeard \/ CloseUnheard \/ ClearSend \/ ClearDone

Worker ==
    SendSession \/ Checks \/ JournalWrite \/ SendFlash \/ Deliver \/ Answer
    \/ Timeout \/ Finish \/ Leave \/ Closing

Next ==
    \/ Start \/ StartRecovery \/ Worker
    \/ PowerLoss \/ Drop \/ Wrong \/ CheckFails \/ Pending \/ Cancel
    \/ CorruptBlock \/ KeyOff \/ CloseCancel \/ Restarted
    \/ ReturnBeside \/ CodesBeside

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ WF_vars(Worker)
    /\ WF_vars(StartRecovery)

NoBootWrite == BootIntact

EraseAfterChecks == eraseOk

NoBlockPastUnacked == blockOk

ResetAfterCheck == resetOk

WrittenIsWhole ==
    run.result = "written" => \A s \in SectorUnits : mod.mem[s] = "new"

InterruptedRecoverable ==
    ~(ModuleWhole \/ ModuleUntouched) => disk = "writing"

NoProtectedWrite ==
    \A a \in Addr \ (FlashRanges \cup RamRanges) : mod.mem[a] = "old"

WireInMap ==
    \A q \in sent :
        CASE q.svc = "erase" -> UnitOf(q.field) \subseteq FlashRanges
          [] q.svc = "hdl" -> q.field \in HelperRam
          [] q.svc = "read" -> q.field \in FlashRanges \ Boot
          [] OTHER -> q.id # "erase"

HelperInRam == \A q \in sent : q.svc = "hdl" => q.field \in RamRanges

HelperBeforeFloor == ~late

CancelBeforeFloor == run.result = "canceled" => ~run.sentErase

PreFloorClean ==
    (run.ph \in {"leave", "ended"} /\ ~run.sentErase /\ ~run.rec)
        => (ModuleWhole \/ ModuleUntouched) /\ disk # "writing"

KeyOffIsReal == cls.off => key = "off"

KeyOffByRule == cls.off => seen.heard /\ seen.tail >= 3

ClearAfterKeyOff == seen.clearOk

HeldStaysQuiet == seen.quietOk

CloseNeedsBurst == run.ph \in CloseStages => run.burst

EveryEndCloses ==
    (run.ph = "leave" /\ run.burst /\ ~Held) ~> run.ph \in CloseStages

CloseEnds == (run.ph = "ask" /\ key = "off" /\ cls.heard) ~> run.ph = "ended"

RecoveryEnds == ~(ModuleWhole \/ ModuleUntouched) ~> ModuleWhole
=============================================================================
