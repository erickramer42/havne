import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: root
    property var plan: ({})
    property string kind: ""
    readonly property bool noInterrupt: kind === "flash" || kind === "restore" || kind === "recover"
    readonly property bool writes: kind !== "dump" || (plan && plan.writes === true)
    property var lines: []
    property var fileLines: []
    property var copies: []
    property var runState: ({})
    property bool running: false
    property bool spent: false
    property bool done: false
    property bool pastFloor: false
    readonly property bool beyondFloor: pastFloor || runState.pastFloor === true
    property bool fileOffered: true
    property string note: ""
    property string pickedFile: ""
    property string pickedSha: ""
    property string pickedLabel: ""
    property var candidates: []
    property bool sameCarAsked: false
    property var vehicles: ({})
    property int noAnswers: 0
    property bool benchOffered: true
    property string refusal: ""
    property string pickRefusal: ""
    property string savedCopy: ""
    property bool overHeld: false
    signal startChosen(var ask)
    signal cancelChosen()
    signal closeChosen()
    signal fileWanted()
    signal benchExportChosen()
    signal copyExportChosen()
    signal backupsChosen()

    onPlanChanged: freshQuestion()
    onKindChanged: freshQuestion()
    onCandidatesChanged: pick.picked = -1
    onSameCarAskedChanged: sameCarPick.picked = -1
    onOverHeldChanged: sameCarPick.picked = -1
    onPickedCandidateChanged: sameCarPick.picked = -1
    onRunStateChanged: { if (running && runState.pastFloor === true) pastFloor = true }
    onRunningChanged: { pastFloor = false; if (running) ownRestoreBox.checked = false }

    function freshQuestion() {
        pickedLabel = ""
        sourceBox.currentIndex = -1
        ownRestoreBox.checked = false
        pick.picked = -1
        sameCarPick.picked = -1
        checklist.clear()
    }

    function copyWords(c) {
        if (!(c.utc > 0))
            return c.name
        const when = new Date(c.utc * 1000).toISOString().replace("T", " ").slice(0, 19) + " UTC"
        const name = plan.title !== undefined && plan.title !== "" ? plan.title : (plan.id ?? "")
        return name !== "" ? qsTr("%1 · %2").arg(when).arg(name) : when
    }

    readonly property string planImageLabel: qsTr("The plan's image")
    readonly property var sources: {
        const out = []
        if (picksImage) {
            if (plan.restoreOnly !== true)
                out.push({ key: "plan", name: "", label: planImageLabel })
            out.push({ key: "file", name: "", label: qsTr("A file of your own...") })
            return out
        }
        for (const c of copies) {
            if (c.copy && parseInt(c.ecu, 16) === parseInt(plan.ecu ?? "0", 16))
                out.push({ key: "copy", name: c.name, label: copyWords(c) })
        }
        if (needsSource && fileOffered)
            out.push({ key: "file", name: "", label: qsTr("A file...") })
        return out
    }
    readonly property bool picksImage: kind === "flash" && fileOffered
    readonly property bool ownFile: picksImage && source !== null && source.key === "file"
    readonly property bool restoresFile: kind === "restore" && source !== null && source.key === "file"
    readonly property var shownLines: ownFile || restoresFile ? fileLines : lines
    readonly property var ownRestoreLine: kind === "flash" ? shownLines.find(l => l.key === "own-restore") ?? null : null
    readonly property bool recovering: kind === "recover"
    readonly property bool needsSource: kind === "restore" || (recovering && plan.restoreOnly === true) || picksImage
    readonly property bool needsPick: recovering && candidates.length > 0
    readonly property bool powerAsked: recovering || overHeld
    readonly property bool powerReady: !powerAsked || checklist.complete
    readonly property string pickedJournal: needsPick && pick.picked >= 0 ? candidates[pick.picked].journal : ""
    readonly property string pickedPrint: needsPick && pick.picked >= 0 ? candidates[pick.picked].fingerprint ?? "" : ""
    readonly property var pickedCandidate: needsPick && pick.picked >= 0 ? candidates[pick.picked] : null
    readonly property bool needsSameCar: (recovering || overHeld) && (needsPick ? pickedCandidate !== null : sameCarAsked)
    readonly property bool pickReady: (!needsPick || sameCarPick.picked === 0) && (!needsSameCar || sameCarPick.picked >= 0)
    readonly property var source: sourceBox.currentIndex >= 0 && sourceBox.currentIndex < sources.length
                                  ? sources[sourceBox.currentIndex] : null
    readonly property bool planImageShown: picksImage && plan.restoreOnly !== true && (source === null || source.key === "plan")
    readonly property bool sourceReady: !needsSource || planImageShown
                                        || (pickedLabel !== "" && source !== null && source.label === pickedLabel
                                            && (source.key !== "file" || (pickedFile !== "" && pickedSha !== "")))
    readonly property bool asking: !running && !done && refusal === ""
    readonly property bool atIgnitionOff: running && runState.phase === "ignition_off"
    readonly property bool writeWhole: beyondFloor && runState.sectorsWhole === true
    readonly property string writeStateWords: writeWhole
        ? qsTr("The write is whole. Canceling now to close is safe.")
        : beyondFloor
          ? qsTr("The write did not finish: the module holds a part-written image and stays held until it is recovered.")
          : qsTr("Nothing was written to the module. Canceling now to close is safe.")

    function primaryWords() {
        switch (kind) {
        case "dump": return qsTr("Copy this module's memory")
        case "flash": return qsTr("Flash this module")
        case "restore": return qsTr("Restore this module")
        default: return noAnswers > 0 ? qsTr("Recover again") : qsTr("Recover this module")
        }
    }
    function titleWords() {
        const name = plan.title !== undefined && plan.title !== "" ? plan.title : (plan.id ?? "")
        if (recovering && (refusal !== "" || name === ""))
            return qsTr("Recover ECU %1").arg(plan.ecu ?? "")
        switch (kind) {
        case "dump": return qsTr("Copy the memory of ECU %1: %2").arg(plan.ecu ?? "").arg(name)
        case "flash": return qsTr("Flash ECU %1: %2").arg(plan.ecu ?? "").arg(name)
        case "restore": return qsTr("Restore ECU %1: %2").arg(plan.ecu ?? "").arg(name)
        default: return qsTr("Recover ECU %1: %2").arg(plan.ecu ?? "").arg(name)
        }
    }
    function clearAnswers() {
        spent = false
        parkedBox.checked = false
        batteryBox.checked = false
        checklist.clear()
        pick.picked = -1
        sameCarPick.picked = -1
    }
    function ask() {
        const a = { index: plan.index, kind: kind,
                    parked: powerAsked ? checklist.keyOnChecked : parkedBox.checked,
                    battery: powerAsked ? checklist.chargerChecked : batteryBox.checked,
                    candidate: needsPick && pick.picked >= 0 ? root.candidates[pick.picked].index : -1,
                    sameCar: needsSameCar && sameCarPick.picked === 0,
                    ownRestore: root.ownRestoreLine !== null && ownRestoreBox.checked,
                    confirmed: true }
        if (ownFile) {
            a.kind = "flash_file"
            a.image = pickedFile
            a.sha256 = pickedSha
        } else if (needsSource && source !== null && source.key !== "plan") {
            if (source.key === "file") {
                a.kind = recovering ? "recover" : "restore_file"
                a.raw = recovering
                a.image = pickedFile
                a.sha256 = pickedSha
            } else {
                a.image = source.name
            }
        }
        return a
    }
    function capitalized(t) { return t.length > 0 ? t.charAt(0).toUpperCase() + t.slice(1) : t }
    function phaseWords(phase) {
        switch (phase) {
        case "checking": return qsTr("Checking")
        case "preconditions": return qsTr("Checking the vehicle")
        case "unlocking": return qsTr("Unlocking the module")
        case "reading": return qsTr("Reading")
        case "comparing": return qsTr("Comparing")
        case "saving": return qsTr("Saving the copy")
        case "erasing": return qsTr("Erasing")
        case "writing": return qsTr("Writing")
        case "verifying": return qsTr("Checking what was written")
        case "leaving": return qsTr("Closing the session")
        case "ignition_off": return qsTr("Waiting for the ignition to go off")
        case "done": return qsTr("Done")
        default: return phase
        }
    }
    function progressText() {
        const s = runState
        if (s.phase === undefined || s.phase === "")
            return ""
        const sectors = s.sectors > 0 ? qsTr(" · sector %1 of %2").arg(s.sectorsDone).arg(s.sectors) : ""
        return qsTr("%1 · %2 %").arg(phaseWords(s.phase)).arg(s.percent ?? 0) + sectors
    }

    implicitHeight: body.implicitHeight + 2 * Theme.pageMargin
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: kind === "dump" ? Theme.outline : Theme.warning

    ColumnLayout {
        id: body
        anchors.fill: parent
        anchors.margins: Theme.pageMargin
        spacing: 10

        Label {
            textFormat: Text.PlainText
            objectName: "operationTitle"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: root.titleWords()
            font.weight: Font.DemiBold
            color: Theme.text
        }
        ColumnLayout {
            objectName: "operationIgnitionPrompt"
            visible: root.atIgnitionOff
            Layout.fillWidth: true
            spacing: 6
            Label {
                textFormat: Text.PlainText
                objectName: "operationIgnitionOff"
                visible: root.atIgnitionOff
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Turn the ignition off now. The codes are cleared once the module stops answering.")
                font.weight: Font.DemiBold
                color: Theme.warning
            }
            Label {
                textFormat: Text.PlainText
                objectName: "operationWriteWhole"
                visible: root.atIgnitionOff && root.noInterrupt
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.writeStateWords
                color: Theme.text
            }
            ThemedButton {
                objectName: "operationIgnitionCancel"
                text: qsTr("Cancel")
                onClicked: root.cancelChosen()
            }
        }
        Repeater {
            model: !root.asking ? [] : root.shownLines.filter(l => l.key !== "own-restore")
            Label {
                id: line
                required property var modelData
                textFormat: Text.PlainText
                objectName: "operationLine_" + modelData.key
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                text: modelData.words
                color: modelData.action ? Theme.warning : Theme.text
            }
        }
        ColumnLayout {
            visible: root.needsSource && root.asking
            Layout.fillWidth: true
            spacing: 4
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.picksImage ? qsTr("What to flash") : qsTr("What to write back")
                color: Theme.textDim
                font.pixelSize: Theme.fontCaption
            }
            PlainComboBox {
                id: sourceBox
                objectName: "operationSource"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                currentIndex: -1
                displayText: currentIndex >= 0 ? currentText : root.planImageShown ? root.planImageLabel : qsTr("Choose one")
                model: root.sources.map(s => s.label)
                onModelChanged: Qt.callLater(() => {
                    const i = root.pickedLabel === "" ? -1 : model.indexOf(root.pickedLabel)
                    if (i < 0)
                        root.pickedLabel = ""
                    currentIndex = i
                })
                onActivated: {
                    root.pickedLabel = currentText
                    if (root.sources[currentIndex].key === "file")
                        root.fileWanted()
                }
            }
            Label {
                textFormat: Text.PlainText
                objectName: "operationFile"
                visible: root.source !== null && root.source.key === "file"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideMiddle
                text: root.pickedFile === "" ? qsTr("No file chosen")
                      : root.pickedSha === "" ? qsTr("%1 · reading its SHA-256").arg(root.pickedFile)
                      : qsTr("%1 · SHA-256 %2").arg(root.pickedFile).arg(root.pickedSha)
                color: Theme.textDim
            }
        }
        RecoveryPick {
            id: pick
            objectName: "recoveryPick"
            visible: root.needsPick && root.asking
            Layout.fillWidth: true
            candidates: root.candidates
            vehicles: root.vehicles
        }
        RecoveryPick {
            id: sameCarPick
            objectName: "recoverySameCar"
            visible: root.needsSameCar && root.asking
            Layout.fillWidth: true
            sameCar: true
            flashing: !root.recovering
            journal: root.pickedCandidate
            vehicles: root.vehicles
        }
        RecoveryChecklist {
            id: checklist
            objectName: "recoveryChecklist"
            visible: root.powerAsked && root.asking
            Layout.fillWidth: true
        }
        ThemedCheckBox {
            id: parkedBox
            objectName: "operationParked"
            visible: root.asking && root.writes && !root.powerAsked
            Layout.fillWidth: true
            text: qsTr("The vehicle is parked, its engine off and the ignition on")
        }
        ThemedCheckBox {
            id: batteryBox
            objectName: "operationBattery"
            visible: root.asking && root.kind !== "dump" && !root.powerAsked
            Layout.fillWidth: true
            text: qsTr("A battery support unit holds the voltage")
        }
        ThemedCheckBox {
            id: ownRestoreBox
            objectName: "operationOwnRestore"
            visible: root.asking && root.ownRestoreLine !== null
            Layout.fillWidth: true
            text: qsTr("I hold my own restore of this module")
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationOwnRestoreNote"
            visible: ownRestoreBox.visible
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: root.ownRestoreLine?.words ?? ""
            color: Theme.text
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationProgress"
            visible: text !== ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: root.running ? root.progressText() : ""
            color: Theme.text
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationNoInterrupt"
            visible: root.running && root.noInterrupt && !root.atIgnitionOff && root.beyondFloor
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Don't interrupt: this takes a while")
            font.weight: Font.DemiBold
            color: Theme.warning
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationCancelClean"
            visible: root.running && root.noInterrupt && !root.atIgnitionOff && !root.beyondFloor
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Cancel stops this cleanly until the first erase. After that the write runs to its end: don't interrupt it.")
            color: Theme.text
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationNote"
            visible: text !== ""
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.capitalized(root.note)
            color: Theme.warning
        }
        Label {
            textFormat: Text.PlainText
            objectName: "operationRefusal"
            visible: text !== ""
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.running || root.done ? "" : root.refusal !== "" ? root.refusal : root.pickRefusal
            font.weight: Font.DemiBold
            color: Theme.danger
        }
        RecoveryRetry {
            objectName: "recoveryRetry"
            visible: root.recovering && root.noAnswers > 0 && !root.running && root.refusal === ""
            Layout.fillWidth: true
            noAnswers: root.noAnswers
            exportable: root.benchOffered
            onExportChosen: root.benchExportChosen()
        }
        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacing
            ThemedButton {
                objectName: "operationStart"
                visible: root.asking && root.pickRefusal === ""
                highlighted: true
                text: root.primaryWords()
                enabled: (root.powerAsked ? root.powerReady : (parkedBox.checked || !root.writes))
                         && root.pickReady && root.sourceReady && !root.spent
                onClicked: { root.spent = true; root.startChosen(root.ask()) }
            }
            ThemedButton {
                objectName: "operationCancel"
                visible: root.running && !root.atIgnitionOff && (!root.noInterrupt || !root.beyondFloor)
                text: qsTr("Cancel")
                onClicked: root.cancelChosen()
            }
            ThemedButton {
                objectName: "operationCopyExport"
                visible: !root.running && root.savedCopy !== ""
                text: qsTr("Export…")
                onClicked: root.copyExportChosen()
            }
            ThemedButton {
                objectName: "operationCopyShow"
                visible: !root.running && root.savedCopy !== ""
                flat: true
                text: qsTr("Show in Backups")
                onClicked: root.backupsChosen()
            }
            ThemedButton {
                objectName: "operationClose"
                visible: !root.running
                text: qsTr("Close")
                onClicked: root.closeChosen()
            }
        }
        Flickable {
            objectName: "operationWarningsBox"
            visible: warningList.count > 0
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: Math.min(warningColumn.implicitHeight, 4 * Theme.touchTarget)
            contentHeight: warningColumn.implicitHeight
            contentWidth: width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Column {
                id: warningColumn
                width: parent.width
                spacing: 4
                Repeater {
                    id: warningList
                    objectName: "operationWarnings"
                    model: !root.running ? [] : (root.runState.warnings ?? []).filter(w => root.writes || !w.startsWith("the vehicle was not said to be parked"))
                    Label {
                        required property string modelData
                        required property int index
                        objectName: "operationWarning_" + index
                        textFormat: Text.PlainText
                        width: warningColumn.width
                        wrapMode: Text.Wrap
                        text: root.capitalized(modelData)
                        color: Theme.warning
                    }
                }
            }
        }
    }
}
