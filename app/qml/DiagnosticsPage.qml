
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

pragma ComponentBehavior: Bound

Page {
    id: root
    background: Rectangle { color: Theme.bg }

    signal connectRequested()
    signal backupsRequested()

    readonly property var ecus: Bridge.diagnostics
    property var vehicles: VehicleBook.empty()
    readonly property var pickedVehicle: VehicleBook.picked(vehicles)
    readonly property string baselineFolder: pickedVehicle !== null ? pickedVehicle.baseline : ""
    readonly property bool canReadAgain: Bridge.connected &&
        ecus.some(e => (e.asked && e.complete) || e.enhanced.asked)

    property bool confirming: false
    property int confirmingModule: -1
    onConfirmingChanged: if (confirming) flick.contentY = 0
    property string savedTo: ""
    property bool clearFailed: false
    property string moduleNotSent: ""
    property string reportNote: ""
    property bool reportFailed: false
    readonly property bool clearing: ecus.some(e => e.clearing || e.enhanced.clearing)
    readonly property bool canClear: Bridge.connected &&
        Bridge.clearTargets.length > 0 && !clearing &&
        Bridge.clearMoving.length === 0 && !Bridge.operation.running
    function canClearModule(e) {
        return Bridge.connected && e.enhanced.clearable && !clearing &&
               Bridge.clearMoving.length === 0 && !Bridge.operation.running
    }
    function moduleClearOpen(channel) {
        confirmingModule = channel
        confirming = true
    }
    readonly property var confirmingEcu: confirmingModule >= 0 && confirmingModule < ecus.length
                                         ? ecus[confirmingModule] : null

    Connections {
        target: Bridge
        function onClearMovingChanged() {
            if (Bridge.clearMoving.length > 0)
                flick.contentY = 0
        }
        function onConnectedChanged() {
            root.confirming = false
            root.confirmingModule = -1
            root.operating = null
            root.unlockWords = ({})
            root.recoverNoAnswers = 0
            root.recoverEcu = ""
            if (Bridge.connected) {
                root.savedTo = ""
                root.clearFailed = false
                root.moduleNotSent = ""
                root.reportNote = ""
                root.reportFailed = false
            }
        }
    }

    property var conversations: JSON.parse(JSON.stringify(Bridge.consent.conversations))
    property int unlocking: -1
    property bool unlockAsking: false
    property string unlockNote: ""
    property var unlockWords: ({})
    property real nowMs: Theme.now().getTime()
    readonly property var unlockEntry: conversations.find(c => c.channel === unlocking) ?? null
    function conversationOf(e) {
        const rx = parseInt(e.ecu, 16)
        return conversations.find(c => c.rx === rx) ?? null
    }
    function canUnlock(c) {
        return c !== null && c.state === "talking" && (c.levels ?? []).length > 0
               && ["none", "failed", "delayed", "busy", "refused"].indexOf(c.unlock) >= 0
    }
    function unlockText(c) {
        if (c === null)
            return ""
        return Bridge.consent.unlockText(c, nowMs) || (unlockWords[String(c.channel)] ?? "")
    }
    function unlockOpen(c) {
        unlocking = c.channel
        unlockDialog.picked = 0
        unlockNote = ""
        unlockAsking = false
        flick.contentY = 0
    }
    function unlockClose() {
        unlocking = -1
        unlockAsking = false
    }
    function unlockSend(level) {
        const r = Bridge.consent.unlock(unlocking, level)
        unlockNote = r.ok ? "" : r.words
        unlockAsking = r.ok
    }
    readonly property bool unlockShown: unlocking >= 0 && unlockEntry !== null && unlockEntry.state === "talking"
    onConversationsChanged: {
        nowMs = Theme.now().getTime()
        const e = conversations.find(c => c.channel === unlocking)
        if (unlocking >= 0 && (e === undefined || e.state !== "talking"))
            unlockClose()
    }
    Connections {
        target: Bridge.consent
        function onUnlockAnswered(channel, ok, words) {
            const kept = Object.assign({}, root.unlockWords)
            kept[String(channel)] = words
            root.unlockWords = kept
            if (channel === root.unlocking)
                root.unlockClose()
        }
    }
    Timer {
        interval: 1000
        repeat: true
        running: root.conversations.some(c => c.delayEndsMs > root.nowMs)
        onTriggered: root.nowMs = Theme.now().getTime()
    }

    property var plans: JSON.parse(JSON.stringify(Bridge.operation.plans))
    property var held: JSON.parse(JSON.stringify(Bridge.operation.held))
    property var candidates: JSON.parse(JSON.stringify(Bridge.operation.candidates))
    property var journals: JSON.parse(JSON.stringify(Bridge.operation.journals))
    property string benchTarget: ""
    property int recoverNoAnswers: 0
    property string recoverEcu: ""
    readonly property var copies: JSON.parse(JSON.stringify(Bridge.operation.copies))
    readonly property var operationState: JSON.parse(JSON.stringify(Bridge.operation.state))
    property var operating: null
    property string operationNote: ""
    property string pickedImage: ""
    property string pickedSha: ""
    function operationAsksAgain() {
        operationPanel.clearAnswers()
        pickedImage = ""
        pickedSha = ""
    }
    function imagePicked(path) {
        pickedImage = path
        pickedSha = ""
        if (path !== "")
            Bridge.operation.hashFile(path)
    }
    function sameEcu(a, b) { return parseInt(a, 16) === parseInt(b, 16) }
    function candidatesOf(ecu) { return candidates.filter(c => sameEcu(c.ecu, ecu)) }
    function benchName() {
        if (operating === null)
            return ""
        if (operationPanel.pickedJournal !== "")
            return operationPanel.pickedJournal
        if (operationPanel.needsPick)
            return ""
        const rows = journals.filter(j => sameEcu(j.ecu, operating.plan.ecu))
        const mine = Bridge.vinKey(vehicles.salt ?? "")
        const own = mine !== "" ? rows.find(j => j.vinKey === mine) : undefined
        return own !== undefined ? own.name : rows.length === 1 ? rows[0].name : ""
    }
    function benchExportOpen() {
        benchTarget = benchName()
        if (benchTarget === "")
            operationNote = qsTr("Pick the journal to export first")
        else
            benchDialog.open()
    }
    property bool canceledAtIgnition: false
    property bool operationDone: false
    property string savedCopy: ""
    function endWords(end) {
        switch (end) {
        case "saved": return savedCopy !== "" ? qsTr("The copy was saved as %1 in Backups").arg(savedCopy)
                                              : qsTr("The copy was saved")
        case "canceled": return qsTr("Canceled")
        case "refused": return qsTr("Refused")
        case "no_answer": return qsTr("The module didn't answer")
        case "differ": return qsTr("What was read back differs")
        case "identity_changed": return qsTr("The module's identity changed")
        case "unlock_refused": return qsTr("The module refused the unlock")
        case "session_lost": return qsTr("The session was lost")
        case "link_lost": return qsTr("The link was lost")
        case "file": return qsTr("The file couldn't be used")
        case "bad_reply": return qsTr("The module sent a reply Havne couldn't use")
        case "engine_running": return qsTr("The engine is running")
        case "moving": return qsTr("The vehicle is moving")
        case "voltage_low": return qsTr("The voltage is too low")
        case "voltage_high": return qsTr("The voltage is too high")
        case "written": return canceledAtIgnition
                               ? qsTr("The write finished. The ignition-off step was canceled, so the codes were not cleared")
                               : qsTr("The write finished")
        case "check_failed": return qsTr("A check failed")
        case "recovery_needed": return qsTr("Recovery is needed")
        case "recovered": return qsTr("Recovered")
        case "identity_unmatched": return qsTr("The module doesn't match")
        case "outside_plan": return qsTr("The run left its plan")
        case "done": return qsTr("Done")
        default: return end
        }
    }
    function endNote(end, words) {
        const recovering = operating !== null && operating.kind === "recover"
        if (end === "identity_unmatched" && recovering) {
            const why = words !== "" ? " (" + words + ")" : ""
            return qsTr("This module doesn't match the journal, so nothing was erased or written%1. If you picked the journal, pick another one; otherwise connect the module the journal was flashing.").arg(why)
        }
        if (end === "no_answer" && recovering)
            return qsTr("The module's bootloader didn't answer.")
        const whole = Bridge.operation.state.whole ?? ""
        const head = whole !== "" && !canceledAtIgnition ? whole.charAt(0).toUpperCase() + whole.slice(1)
                                                         : endWords(end)
        if (words === "")
            return head
        const tail = words.charAt(0).toUpperCase() + words.slice(1)
        return head.endsWith(".") ? qsTr("%1 %2").arg(head).arg(tail) : qsTr("%1. %2").arg(head).arg(tail)
    }
    function plansOf(e) { return plans.filter(p => sameEcu(p.ecu, e.ecu)) }
    function heldOf(e) { return held.find(h => sameEcu(h.ecu, e.ecu)) ?? null }
    readonly property bool canOperate: Bridge.connected && !Bridge.operation.running && operating === null
    function operationOpen(plan, kind) {
        operating = { plan: plan, kind: kind,
                      lines: JSON.parse(JSON.stringify(Bridge.operation.confirmFor(plan.index, kind))),
                      fileLines: kind !== "flash" && kind !== "restore" ? []
                                 : JSON.parse(JSON.stringify(Bridge.operation.confirmFor(plan.index, kind === "flash" ? "flash_file" : "restore_file"))) }
        operationNote = ""
        operationDone = false
        savedCopy = ""
        canceledAtIgnition = false
        operationAsksAgain()
        if (kind !== "dump")
            Bridge.operation.refreshCopies()
        flick.contentY = 0
    }
    property var sessionPlugin: JSON.parse(JSON.stringify(Bridge.operation.plugin))
    property var namedPlugins: []
    function journalPrints(ecu) {
        const picks = candidatesOf(ecu)
        if (picks.length > 0)
            return picks.map(c => c.fingerprint ?? "")
        const mine = Bridge.vinKey(vehicles.salt ?? "")
        return journals.filter(j => sameEcu(j.ecu, ecu) && (mine === "" || !j.vinKnown || j.vinKey === mine))
                       .map(j => j.fingerprint ?? "")
    }
    function pluginLabel(print) {
        const p = namedPlugins.find(e => e.fingerprint === print && e.name !== "")
        if (p !== undefined)
            return p.name
        const short = print.slice(0, 16).toUpperCase().replace(/(.{4})(?=.)/g, "$1 ")
        return qsTr("a plugin with fingerprint %1").arg(short)
    }
    function pluginRefusal(prints) {
        const mine = sessionPlugin.fingerprint ?? ""
        if (prints.length === 0 || prints.some(p => p === "" || p === mine))
            return ""
        const others = prints.filter((p, i) => prints.indexOf(p) === i)
        const names = others.map(p => pluginLabel(p)).join(qsTr(" or "))
        if (!others.every(p => namedPlugins.some(e => e.installed && e.fingerprint === p)))
            return qsTr("This flash was begun by %1, which isn't installed. Import it (Settings, Signals), connect with it, then Recover again.").arg(names)
        const running = sessionPlugin.name ?? ""
        if (running === names)
            return qsTr("This flash was begun by another version of %1 than this session runs. Import that version (Settings, Signals), connect again, then Recover again.").arg(names)
        return running !== ""
               ? qsTr("This flash was begun by %1, and this session runs %2. Pick %1 for this vehicle (Settings, Signals), connect again, then Recover again.").arg(names).arg(running)
               : qsTr("This flash was begun by %1. Pick %1 for this vehicle (Settings, Signals), connect again, then Recover again.").arg(names)
    }
    function recoverRefusal(plan) {
        const other = pluginRefusal(journalPrints(plan.ecu))
        if (other !== "" || plan.index >= 0)
            return other
        return qsTr("No flash plan recovers ECU %1: its plugin's consent is needed").arg(plan.ecu)
    }
    function recoverOpen(ecu) {
        if (!canOperate)
            return
        namedPlugins = JSON.parse(JSON.stringify(Bridge.plugins())).filter(p => p.ok !== false)
                       .map(p => ({ fingerprint: p.fingerprint ?? "", name: p.name ?? "", installed: true }))
                       .concat(JSON.parse(JSON.stringify(Bridge.consent.records))
                               .map(r => ({ fingerprint: r.fingerprint, name: r.name ?? "", installed: false })))
        const held = heldOf({ ecu: ecu })
        const flashes = plans.filter(p => sameEcu(p.ecu, ecu) && p.kind === "flash")
        const plan = flashes.find(p => held !== null && p.index === held.operation) ?? flashes[0]
        if (plan === undefined && pluginRefusal(journalPrints(ecu)) === "") {
            reportFailed = true
            reportNote = qsTr("No flash plan recovers ECU %1: its plugin's consent is needed").arg(ecu)
            return
        }
        reportNote = ""
        if (recoverEcu !== ecu)
            recoverNoAnswers = 0
        recoverEcu = ecu
        operationOpen(plan ?? { index: -1, ecu: ecu, kind: "flash" }, "recover")
    }
    function refusalNote(words) {
        const recovering = operating !== null && operating.kind === "recover"
        if (recovering && words.indexOf("begun by another plugin") >= 0)
            return qsTr("%1. Import the plugin that began this journal (Settings, Signals), then Recover again.").arg(words)
        if (recovering && words.indexOf("begun by another plan") >= 0)
            return qsTr("%1. Recover from the plan that began this journal.").arg(words)
        return words
    }
    function operationStart(ask) {
        if (operationPanel.refusal !== "" || operationPanel.pickRefusal !== "")
            return
        const r = Bridge.operation.start(ask)
        operationNote = r.ok ? "" : refusalNote(r.words)
        if (!r.ok)
            operationPanel.spent = false
    }
    function operationCancel() {
        canceledAtIgnition = root.operationState.phase === "ignition_off"
        const r = Bridge.operation.cancel()
        operationNote = r.words
        if (r.pastFloor === true)
            operationPanel.pastFloor = true
    }
    Connections {
        target: Bridge.operation
        function onStarted(ok, words) {
            if (ok)
                root.operationDone = false
            if (!ok) {
                root.operationNote = root.refusalNote(words)
                operationPanel.spent = false
            }
        }
        function onCopyAnswered(what, name, ok, words) {
            if (what === "journal")
                root.operationNote = words
            if (what === "hash" && name === root.pickedImage)
                root.pickedSha = ok ? words : ""
        }
        function onEnded(end, words) {
            if (root.operating !== null && root.operating.kind === "recover")
                root.recoverNoAnswers = end === "no_answer" ? root.recoverNoAnswers + 1
                                        : end === "recovered" ? 0 : root.recoverNoAnswers
            root.savedCopy = end === "saved" ? (Bridge.operation.state.name ?? "") : ""
            root.operationNote = root.endNote(end, words)
            if (end === "saved")
                Bridge.readDiagnostics()
            root.operationDone = root.operating !== null && (root.operating.kind !== "recover" || end === "recovered")
                                 && root.heldOf(root.operating.plan) === null
            root.operationAsksAgain()
            if (root.operating !== null && root.operating.kind !== "recover"
                    && root.heldOf(root.operating.plan) !== null)
                root.operating = { plan: root.operating.plan, kind: "recover",
                                   lines: JSON.parse(JSON.stringify(Bridge.operation.confirmFor(root.operating.plan.index, "recover"))) }
        }
    }

    function clearCodes() {
        const module = confirmingEcu
        const channel = confirmingModule
        confirming = false
        confirmingModule = -1
        moduleNotSent = ""
        clearFailed = false
        if (module !== null) {
            savedTo = Bridge.clearModuleCodes(channel)
            moduleNotSent = savedTo === "" ? module.ecu : ""
            return
        }
        savedTo = Bridge.clearDiagnostics()
        clearFailed = savedTo === ""
    }

    function saveReportTo(url, filterIndex) {
        const r = Bridge.saveHealthReport(url, filterIndex, baselineFolder)
        reportFailed = !r.ok
        reportNote = r.ok ? qsTr("Report saved: %1").arg(r.summary)
                          : qsTr("Report not saved: %1").arg(r.words)
        return r.ok
    }

    function statusText() {
        if (Bridge.connecting) return qsTr("Connecting…")
        if (Bridge.disconnecting) return qsTr("Disconnecting…")
        if (!Bridge.connected)
            return ecus.length > 0 ? qsTr("Disconnected: the last read is shown")
                                   : qsTr("Connect a session to read trouble codes")
        if (ecus.length === 0)
            return qsTr("This session asks the vehicle nothing, so it reads no codes")
        if (clearing)
            return qsTr("Clearing: reading the engine and vehicle speeds, then clearing")
        if (clearFailed)
            return qsTr("Nothing was cleared: the report wasn't saved or the clear wasn't sent (the Activity page says why)")
        if (moduleNotSent !== "")
            return qsTr("Nothing was sent to ECU %1 (the Activity page says why)").arg(moduleNotSent)
        if (savedTo !== "")
            return qsTr("The report was saved before the clear: %1").arg(savedTo)
        return qsTr("Read at connect · Clear codes… asks first and saves the report")
    }

    function ecuState(e) {
        if (!e.asked)
            return e.enhanced.asked ? qsTr("Standard codes not read: diagnose=0, poll= or a profile that asks nothing")
                                    : qsTr("Not read: diagnose=0, poll= or a profile that asks nothing")
        if (e.clearing) return qsTr("Clearing…")
        if (!e.complete) return qsTr("Reading…")
        const lists = e.lists || []
        if (e.readiness === "unasked" && lists.every(l => l.outcome === "unasked"))
            return e.notOpened ? qsTr("Not read: no room") : qsTr("Not read")
        if (e.readiness === "unanswered" && lists.every(l => l.outcome === "unanswered"))
            return qsTr("No response")
        return qsTr("Read")
    }

    function clearText(e) {
        switch (e.clear) {
        case "cleared":
            return qsTr("Cleared. What follows is the ECU's read after the clear")
        case "refused":
            if (e.clearRunning && e.clearNrc.endsWith(" 22"))
                return qsTr("This ECU won't clear with the engine running (%1): stop and turn it off, then try again. Nothing was erased").arg(e.clearNrc)
            return qsTr("The ECU refused the clear (%1): nothing was erased").arg(e.clearNrc)
        case "unanswered":
            return qsTr("No answer to the clear. What follows is the ECU's read after it")
        case "engineRunning":
            return qsTr("Not sent: the engine is running (%1 rpm). Stop it, leave the ignition on, and clear again").arg(e.clearRpm)
        case "noEngineSpeed":
            return e.clearNrc !== ""
                ? qsTr("Not sent: the engine ECU refused its engine speed (%1). Nothing was erased").arg(e.clearNrc)
                : qsTr("Not sent: no engine speed came. Turn the ignition on and clear again; if this connection doesn't read the engine ECU, add it")
        case "reportChanged":
            return qsTr("Not sent: the report changed after it was saved. Clear again to save this one")
        case "moving":
            return qsTr("Not sent: the vehicle was moving (%1)").arg(e.clearSpeed)
        case "noVehicleSpeed":
            return e.clearNrc !== ""
                ? qsTr("Not sent: the ECU didn't give the vehicle speed (%1)").arg(e.clearNrc)
                : qsTr("Not sent: the ECU didn't give the vehicle speed")
        case "notEmissions":
            return qsTr("Not sent: this ECU gave no emissions answer (01 00 or 03), so it isn't cleared with them")
        case "notOpened":
            return qsTr("Not sent: no room to open this ECU for the clear: live data holds every filter the adapter has")
        case "notRead":
            return qsTr("Not sent: its codes weren't read. Read, then clear again")
        default:
            return ""
        }
    }

    function milText(e) {
        switch (e.readiness) {
        case "answered":
            if (!e.mil) return qsTr("Check-engine light off")
            return e.dtcCount === 1 ? qsTr("Check-engine light on · 1 confirmed code")
                                    : qsTr("Check-engine light on · %1 confirmed codes").arg(e.dtcCount)
        case "refused":    return qsTr("Readiness refused (%1)").arg(e.readinessNrc)
        case "unanswered": return qsTr("Readiness: no answer")
        default:           return e.complete ? qsTr("Readiness: not asked") : qsTr("Reading…")
        }
    }

    function milColor(e) {
        if (e.readiness !== "answered") return Theme.textDim
        return e.mil ? Theme.danger : Theme.success
    }

    function listTitle(key) {
        switch (key) {
        case "stored":  return qsTr("Stored")
        case "pending": return qsTr("Pending")
        default:        return qsTr("Permanent")
        }
    }

    function listHint(key) {
        switch (key) {
        case "stored":  return qsTr("confirmed faults")
        case "pending": return qsTr("seen once, not yet confirmed")
        default:        return qsTr("cleared only by the ECU, once its monitor passes")
        }
    }

    function titlesText(list) {
        if (list.outcome !== "answered") return ""
        return list.codes.map((c, i) => list.titles[i] !== "" ? c + "  " + list.titles[i] : "")
                         .filter(line => line !== "").join("\n")
    }

    function codesText(list) {
        switch (list.outcome) {
        case "answered":
            if (list.codes.length === 0) return qsTr("None")
            return list.more > 0 ? list.codes.join("  ") + "  " + qsTr("and %1 more").arg(list.more)
                                 : list.codes.join("  ")
        case "refused":    return qsTr("Refused (%1)").arg(list.nrc)
        case "unanswered": return qsTr("No answer")
        default:           return qsTr("Not asked yet")
        }
    }

    function freezeText(f) {
        switch (f.outcome) {
        case "answered":
            if (!f.stored) return qsTr("None stored")
            return f.title !== "" ? qsTr("Stored by %1 (%2)").arg(f.code, f.title)
                                  : qsTr("Stored by %1").arg(f.code)
        case "refused":    return qsTr("Refused (%1)").arg(f.nrc)
        case "unanswered": return qsTr("No answer")
        default:           return qsTr("Not asked yet")
        }
    }

    function readinessSummary(e) {
        const done = e.monitors.filter(m => m.complete).length
        return qsTr("%1 of %2 complete").arg(done).arg(e.monitors.length)
    }

    function cycleText(m) {
        if (!m.cycleEnabled)
            return qsTr("Off")
        return m.cycleComplete ? qsTr("Done") : qsTr("Not yet")
    }

    readonly property int rowsMaxWidth: 480

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pageMargin
        spacing: 12

        GridLayout {
            id: headerGrid
            readonly property bool twoRows: root.width < 560
            Layout.fillWidth: true
            columns: twoRows ? 1 : 3
            columnSpacing: 10
            rowSpacing: Theme.spacing
            PageHeader {
                objectName: "diagnosticsHeader"
                visible: !headerGrid.twoRows
                title: Theme.compact ? qsTr("Codes") : qsTr("Diagnostics")
            }
            Item {
                visible: !headerGrid.twoRows
                Layout.fillWidth: true
            }
            GridLayout {
                id: actions
                objectName: "diagnosticsActions"
                readonly property bool twoRows: headerGrid.twoRows
                readonly property real touchMin: Theme.compact ? Theme.touchTarget : 0
                Layout.fillWidth: twoRows
                columns: twoRows ? 3 : 4
                columnSpacing: Theme.spacing
                rowSpacing: Theme.spacing
                ThemedButton {
                    id: saveReport
                    objectName: "saveReport"
                    visible: Bridge.connected
                    enabled: !root.confirming
                    compact: actions.twoRows
                    text: actions.twoRows ? qsTr("Report…") : qsTr("Save report…")
                    Accessible.name: qsTr("Save the health report")
                    Layout.row: 0
                    Layout.column: actions.twoRows ? 1 : 0
                    Layout.fillWidth: actions.twoRows
                    Layout.preferredWidth: actions.twoRows ? 0 : -1
                    onClicked: reportDialog.open()
                }
                ThemedButton {
                    id: readAgain
                    objectName: "readAgain"
                    visible: Bridge.connected
                    enabled: root.canReadAgain && !root.clearing && !root.confirming && !Bridge.readingCodes
                    compact: actions.twoRows
                    text: qsTr("Read")
                    Layout.row: 0
                    Layout.column: actions.twoRows ? 0 : 1
                    Layout.fillWidth: actions.twoRows
                    Layout.preferredWidth: actions.twoRows ? 0 : -1
                    onClicked: Bridge.readDiagnostics()
                }
                ThemedButton {
                    id: clearCodes
                    objectName: "clearCodes"
                    parent: actions.twoRows ? statusRow : actions
                    visible: Bridge.connected
                    enabled: root.canClear && !root.confirming
                    flat: actions.twoRows
                    text: qsTr("Clear codes…")
                    Layout.row: 0
                    Layout.column: actions.twoRows ? -1 : 2
                    onClicked: root.confirming = true
                }
                ThemedButton {
                    id: copyTriage
                    objectName: "copyTriage"
                    visible: Bridge.connected
                    enabled: root.canReadAgain && !root.clearing && !root.confirming && !Bridge.readingCodes
                    compact: actions.twoRows
                    text: qsTr("Copy triage")
                    Layout.row: 0
                    Layout.column: actions.twoRows ? 2 : 3
                    Layout.fillWidth: actions.twoRows
                    Layout.preferredWidth: actions.twoRows ? 0 : -1
                    onClicked: Bridge.requestTriage()
                }
                Connections {
                    target: Bridge
                    function onTriageTextReady(text) {
                        triageBuffer.text = text
                        triageBuffer.selectAll()
                        triageBuffer.copy()
                        triageBuffer.text = ""
                    }
                }
                TextEdit {
                    id: triageBuffer
                    visible: false
                    textFormat: TextEdit.PlainText
                    Layout.preferredWidth: 0
                    Layout.preferredHeight: 0
                }
            }
        }

        DocumentSaveDialog {
            id: reportDialog
            objectName: "reportDialog"
            title: qsTr("Save the health report")
            defaultSuffix: "txt"
            nameFilters: [qsTr("Text (*.txt)"), qsTr("JSON (*.json)")]
            currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
            currentFile: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
                         + "/health-report.txt"
            onAccepted: root.saveReportTo(reportDialog.selectedFile,
                                          reportDialog.selectedNameFilter.index)
            onFailed: words => { root.reportFailed = true; root.reportNote = qsTr("Report not saved: %1").arg(words) }
        }

        RowLayout {
            id: statusRow
            readonly property real touchMin: Theme.compact ? Theme.touchTarget : 0
            Layout.fillWidth: true
            spacing: Theme.spacing

            Label {
                textFormat: Text.PlainText
                objectName: "diagnosticsStatus"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.statusText()
                color: Theme.textDim
            }
            ThemedButton {
                objectName: "diagnosticsConnect"
                visible: !Bridge.connected && !Bridge.connecting && !Bridge.disconnecting
                text: qsTr("Connect…")
                onClicked: root.connectRequested()
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "reportNote"
            visible: root.reportNote !== ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: root.reportNote
            color: root.reportFailed ? Theme.danger : Theme.textDim
        }

        Label {
            textFormat: Text.PlainText
            objectName: "talkerChoice"
            readonly property var names: root.sessionPlugin.choose ?? []
            visible: Bridge.connected && names.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Unlock, Copy memory and Flash wait for a choice: %1 talk to modules. Choose one on the vehicle's card (Settings, Signals), then connect again.")
                      .arg(names.length === 2 ? qsTr("%1 and %2").arg(names[0]).arg(names[1]) : names.join(qsTr(", ")))
            color: Theme.warning
        }

        Flickable {
            id: flick
            objectName: "diagnosticsFlick"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: cards.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: flick.contentHeight > flick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
            }

            ColumnLayout {
                id: cards
                width: flick.width - 12
                spacing: 12

                Rectangle {
                    objectName: "clearConfirmPanel"
                    visible: root.confirming && Bridge.connected
                    Layout.fillWidth: true
                    implicitHeight: confirmBody.implicitHeight + 2 * Theme.pageMargin
                    radius: Theme.radius
                    color: Theme.elevated
                    border.width: 1
                    border.color: Theme.warning

                    ColumnLayout {
                        id: confirmBody
                        anchors.fill: parent
                        anchors.margins: Theme.pageMargin
                        spacing: 10

                        Label {
                            textFormat: Text.PlainText
                            objectName: "clearConfirmTitle"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: root.confirmingEcu !== null
                                  ? qsTr("Clear the module's own trouble codes of ECU %1?").arg(root.confirmingEcu.ecu)
                                  : qsTr("Clear the trouble codes of ECU %1?").arg(Bridge.clearTargets.join(", "))
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "clearConfirmText"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: Theme.text
                            text: (root.confirmingEcu !== null
                                   ? qsTr("Clears the module's own trouble codes (UDS 14): its freeze frames and snapshots go and its readiness monitors start over. The read after shows what remains.")
                                   : (Bridge.clearReachesBus
                                   ? qsTr("On this car (before CAN) one clear reaches every module on the bus, a module Havne has no channel for too; it is sent only when every module that answered is in the list above.") + "\n\n"
                                   : "") +
                                  (Bridge.clearFindsNothing
                                   ? qsTr("No codes are stored and the check-engine light is off: a clear now only sets the readiness monitors back to incomplete and resets any values the manufacturer chose.") + "\n\n"
                                   : "") +
                                  qsTr("Each ECU that obeys erases its stored and pending codes and its freeze frame, turns the check-engine light off, and sets its readiness monitors back to incomplete. Permanent codes stay: only the ECU clears them, once its monitor passes. Until the monitors complete again, which takes some driving, the car can fail an emissions inspection.")) +
                                  "\n\n" +
                                  qsTr("A clear works best with the engine off and the ignition on; some ECUs refuse it while the engine runs. Havne asks each ECU its engine and vehicle speeds first, and asks once more before clearing a moving vehicle. The report is saved to the recordings folder first; if it can't be saved, nothing is sent.")
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: Theme.spacing
                            ThemedButton {
                                objectName: "clearConfirm"
                                highlighted: true
                                text: qsTr("Clear codes")
                                baseColor: Theme.danger
                                textColor: Theme.textOnDanger
                                hoverColor: Qt.lighter(Theme.danger, 1.15)
                                pressedColor: Qt.darker(Theme.danger, 1.2)
                                enabled: root.confirmingEcu !== null ? root.canClearModule(root.confirmingEcu)
                                                                     : root.canClear
                                onClicked: root.clearCodes()
                            }
                            ThemedButton {
                                objectName: "clearCancel"
                                text: qsTr("Cancel")
                                onClicked: {
                                    root.confirming = false
                                    root.confirmingModule = -1
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    objectName: "clearMovingPanel"
                    visible: Bridge.connected && Bridge.clearMoving.length > 0
                    Layout.fillWidth: true
                    implicitHeight: movingBody.implicitHeight + 2 * Theme.pageMargin
                    radius: Theme.radius
                    color: Theme.elevated
                    border.width: 1
                    border.color: Theme.danger

                    ColumnLayout {
                        id: movingBody
                        anchors.fill: parent
                        anchors.margins: Theme.pageMargin
                        spacing: 10

                        Label {
                            textFormat: Text.PlainText
                            objectName: "clearMovingTitle"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: Bridge.clearMovingSpeed !== ""
                                ? qsTr("The vehicle reads %1. Clear ECU %2 anyway?")
                                      .arg(Bridge.clearMovingSpeed)
                                      .arg(Bridge.clearMoving.join(", "))
                                : qsTr("ECU %1 didn't give the vehicle speed. Clear it anyway?")
                                      .arg(Bridge.clearMoving.join(", "))
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "clearMovingText"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: Theme.text
                            text: qsTr("A clear can also reset other values the manufacturer chose, so the engine may run differently for a while. The report saved before the clear holds these codes.")
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: Theme.spacing
                            ThemedButton {
                                objectName: "clearMovingConfirm"
                                text: qsTr("Clear while moving")
                                baseColor: Theme.danger
                                textColor: Theme.textOnDanger
                                hoverColor: Qt.lighter(Theme.danger, 1.15)
                                pressedColor: Qt.darker(Theme.danger, 1.2)
                                onClicked: Bridge.clearDiagnosticsMoving()
                            }
                            ThemedButton {
                                objectName: "clearMovingCancel"
                                text: qsTr("Cancel")
                                onClicked: Bridge.cancelClearMoving()
                            }
                        }
                    }
                }

                OperationPanel {
                    id: operationPanel
                    objectName: "operationPanel"
                    visible: root.operating !== null && Bridge.connected
                    Layout.fillWidth: true
                    plan: root.operating !== null ? root.operating.plan : ({})
                    kind: root.operating !== null ? root.operating.kind : ""
                    lines: root.operating !== null ? root.operating.lines : []
                    fileLines: root.operating !== null ? (root.operating.fileLines ?? []) : []
                    copies: root.copies
                    candidates: root.operating !== null ? root.candidatesOf(root.operating.plan.ecu) : []
                    refusal: root.operating !== null && root.operating.kind === "recover" ? root.recoverRefusal(root.operating.plan) : ""
                    pickRefusal: operationPanel.pickedPrint !== "" ? root.pluginRefusal([operationPanel.pickedPrint]) : ""
                    overHeld: root.operating !== null && root.operating.kind === "flash" && root.heldOf(root.operating.plan) !== null
                    sameCarAsked: root.operating !== null && (root.operating.kind === "flash" || root.operating.kind === "recover") && root.heldOf(root.operating.plan)?.sameCar === true
                    vehicles: root.vehicles
                    noAnswers: root.recoverNoAnswers
                    benchOffered: root.benchName() !== ""
                    onBenchExportChosen: root.benchExportOpen()
                    runState: root.operationState
                    running: Bridge.operation.running
                    done: root.operationDone
                    fileOffered: !Theme.mobile
                    note: root.operationNote
                    pickedFile: root.pickedImage
                    pickedSha: root.pickedSha
                    onStartChosen: ask => root.operationStart(ask)
                    onCancelChosen: root.operationCancel()
                    onCloseChosen: root.operating = null
                    onFileWanted: imageDialog.open()
                    savedCopy: root.savedCopy
                    onCopyExportChosen: {
                        copyExportDialog.selectedFile = copyExportDialog.currentFolder.toString().replace(/\/$/, "")
                                                        + "/" + root.savedCopy + ".havnedump"
                        copyExportDialog.open()
                    }
                    onBackupsChosen: root.backupsRequested()
                }

                DocumentSaveDialog {
                    id: copyExportDialog
                    objectName: "copyExportDialog"
                    title: qsTr("Export a copy")
                    nameFilters: [qsTr("Havne copies (*.havnedump)")]
                    defaultSuffix: "havnedump"
                    onAccepted: Bridge.operation.exportCopy(root.savedCopy, selectedFile)
                    onFailed: words => root.operationNote = words
                }

                FolderDialog {
                    id: benchDialog
                    objectName: "benchFolderDialog"
                    title: qsTr("Choose where to put the bench flash package")
                    currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
                    onAccepted: Bridge.operation.exportJournal(root.benchTarget, selectedFolder)
                }

                UnlockDialog {
                    id: unlockDialog
                    objectName: "unlockDialog"
                    visible: root.unlockShown
                    Layout.fillWidth: true
                    conversation: root.unlockEntry ?? ({})
                    lines: visible ? Bridge.consent.unlockLines() : []
                    asking: root.unlockAsking
                    note: root.unlockNote
                    onUnlockChosen: level => root.unlockSend(level)
                    onCancelChosen: root.unlockClose()
                }

                Rectangle {
                    id: inspectionCard
                    readonly property var entry: Bridge.inspection
                    objectName: "inspectionCard"
                    visible: entry.verdict !== ""
                    Layout.fillWidth: true
                    implicitHeight: inspectionBody.implicitHeight + 2 * Theme.pageMargin
                    radius: Theme.radius
                    color: Theme.surface

                    ColumnLayout {
                        id: inspectionBody
                        anchors.fill: parent
                        anchors.margins: Theme.pageMargin
                        spacing: 6

                        SectionLabel { text: qsTr("Inspection readiness") }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "inspectionText"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: inspectionCard.entry.text
                            color: inspectionCard.entry.verdict === "ready" ? Theme.success
                                 : inspectionCard.entry.verdict === "mil_on" ? Theme.danger
                                 : Theme.warning
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "inspectionRule"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: inspectionCard.entry.rule
                            color: Theme.textDim
                            font.pixelSize: Theme.fontCaption
                        }
                    }
                }

                Repeater {
                    model: root.ecus
                    delegate: EcuCard { host: root }
                }

                Rectangle {
                    objectName: "dtcLookup"
                    Layout.fillWidth: true
                    implicitHeight: lookupBody.implicitHeight + 2 * Theme.pageMargin
                    radius: Theme.radius
                    color: Theme.surface

                    ColumnLayout {
                        id: lookupBody
                        anchors.fill: parent
                        anchors.margins: Theme.pageMargin
                        spacing: 6

                        SectionLabel { text: qsTr("Look up a code") }
                        ThemedTextField {
                            id: dtcLookupField
                            objectName: "dtcLookupField"
                            Layout.fillWidth: true
                            Layout.maximumWidth: 300
                            maximumLength: 16
                            placeholderText: qsTr("P0301")
                            inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
                        }
                        Label {
                            textFormat: Text.PlainText
                            readonly property string summary: Bridge.describeDtc(dtcLookupField.text)
                            objectName: "dtcLookupResult"
                            visible: summary !== ""
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: summary.charAt(0).toUpperCase() + summary.slice(1)
                            color: Theme.text
                        }
                    }
                }
            }
        }
    }

    DocumentOpenDialog {
        id: imageDialog
        title: root.operating !== null && root.operating.kind === "flash" ? qsTr("Choose the file to flash")
                                                                           : qsTr("Choose the image to write back")
        onAccepted: root.imagePicked(Bridge.operation.localPathOf(selectedFile))
    }
}
