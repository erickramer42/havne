
import QtQuick

pragma ComponentBehavior: Bound

Item {
    required property SettingsPage host

    property string formService: "22"
    property string formOrder: "be"
    property string formKind: "number"
    property string formGroup: ""
    property string formProblem: ""
    property string formNote: ""
    property var readResult: null
    property string editingKey: ""
    property string readOnceFor: ""

    readonly property string pickedId: host.pickedVehicle !== null ? host.pickedVehicle.id : ""
    onPickedIdChanged: {
        host.confirming = ""
        host.importPart.discardImport()   // a file waiting was read for the last vehicle
        host.rowActionsPart.openRow = ""
        vinPickNote = ""
        clearForm()
        dropAnotherVehiclesProfile()
    }

    onIdleChanged: {
        if (idle)
            dropAnotherVehiclesProfile()
        else
            vinPickNote = ""
    }

    function dropAnotherVehiclesProfile() {
        if (!idle)
            return
        const p = host.uriPart.profileChoice
        if (!p.startsWith("user.") && !p.startsWith("plugin."))
            return
        if (host.picksPart.picksNow().indexOf(p) < 0)
            host.uriPart.chooseProfile("default")
    }

    function clearForm() {
        fillForm(SignalForm.emptyFields())
    }

    function readForm() {
        return { name: host.ownFormPart.formName.text, rx: host.ownFormPart.formRx.text, tx: host.ownFormPart.formTx.text, service: formService,
                 number: host.ownFormPart.formNumber.text, byte: host.ownFormPart.formByte.text, bits: host.ownFormPart.formBits.text,
                 bit: host.ownFormPart.formBit.text, order: formOrder, signed: host.ownFormPart.formSigned.checked,
                 bytes: host.ownFormPart.formBytes.text, scale: host.ownFormPart.formScale.text, offset: host.ownFormPart.formOffset.text,
                 unit: host.ownFormPart.formUnit.text, decimals: host.ownFormPart.formDecimals.text, group: formGroup,
                 kind: formKind, values: host.ownFormPart.formValues.text, expr: host.ownFormPart.computedPart.formExpr.text }
    }

    function fillForm(f) {
        host.ownFormPart.formName.text = f.name
        host.ownFormPart.formRx.text = f.rx
        host.ownFormPart.formTx.text = f.tx
        formService = f.service
        host.ownFormPart.formNumber.text = f.number
        host.ownFormPart.formByte.text = f.byte
        host.ownFormPart.formBits.text = f.bits
        host.ownFormPart.formBit.text = f.bit
        formOrder = f.order
        host.ownFormPart.formSigned.checked = f.signed
        host.ownFormPart.formBytes.text = f.bytes
        host.ownFormPart.formScale.text = f.scale
        host.ownFormPart.formOffset.text = f.offset
        host.ownFormPart.formUnit.text = f.unit
        host.ownFormPart.formDecimals.text = f.decimals
        formGroup = f.group
        formKind = f.kind
        host.ownFormPart.formValues.text = f.values
        host.ownFormPart.computedPart.formExpr.text = f.expr
        formProblem = ""
        formNote = ""
        readResult = null
        editingKey = ""
    }

    function readOnceAdapter() {
        const typed = host.connectPart.uriField.text.trim()
        if (/^(j2534|elm327|dvi|socketcan):[/]{2}/i.test(typed))
            return typed
        return host.pickedVehicle !== null ? host.pickedVehicle.uri : ""
    }

    function readOnceDraft() {
        formProblem = ""
        formNote = ""
        readResult = null
        const f = readForm()
        readOnceFor = pickedId
        const why = Bridge.readOnce(readOnceAdapter(), SignalForm.draft(f), SignalForm.moduleOf(f))
        if (why !== "")
            formProblem = why
    }

    function readResultText(r) {
        if (r === null)
            return ""
        if (r.ok)
            return qsTr("Asked %1, got %2: %3").arg(r.request, r.reply, r.value)
        return r.reply !== "" ? qsTr("Asked %1, got %2: %3").arg(r.request, r.reply, r.words)
                              : qsTr("Asked %1: %2").arg(r.request, r.words)
    }

    function formWords(words) {
        return String(words).replace(/^line \d+, column \d+: /, "")
    }

    function saveOwn(doc, note) {
        const file = Object.assign({}, doc)
        delete file.notes   // the variant's written header line, not the file's
        const place = host.ownPlace
        const r = Bridge.keepSignalText(JSON.stringify(file, null, 2),
                                        place !== null ? place.plugin.sha256 : "",
                                        place !== null ? place.variant : "", pickedId)
        if (!r.ok) {
            formProblem = formWords(r.words)
            return false
        }
        ++host.picksPart.storeRev
        if (place === null) {
            const profile = r.profiles[0]
            let next = VehicleBook.setOwn(host.vehicles, profile)
            const picked = Bridge.pickVariant(VehicleBook.picked(next).picks, profile)
            if (picked.ok)
                next = VehicleBook.setPicks(next, picked.picks)
            host.saveVehicles(next)
        }
        formProblem = ""
        formNote = note
        return true
    }

    function ownName(label) {
        return qsTr("%1 signals").arg(String(label).trim())
    }

    function saveDraft() {
        formNote = ""
        readResult = null
        if (host.pickedVehicle === null)
            return false
        const f = readForm()
        if (f.kind === "computed") return host.ownFormPart.computedPart.save(f)
        const signal = SignalForm.draft(f)
        const named = host.ownSignals.find(s => s.name === signal.name && s.key !== editingKey)
        if (editingKey !== "" && named !== undefined) {
            formProblem = qsTr("%1 is saved already: give this one another name").arg(named.name)
            return false
        }
        signal.key = SignalForm.keyFor(host.ownSignals, signal.name, editingKey)
        const base = host.ownFile !== null ? host.ownFile
            : SignalForm.emptyFile(host.pickedVehicle.label, ownName(host.pickedVehicle.label))
        const module = SignalForm.moduleOf(f)
        const move = SignalForm.requestIdMove(base, signal, module, editingKey)
        const note = move === null ? qsTr("%1 saved in %2").arg(signal.name, base.name)
            : qsTr("%1 saved in %2; %3 asks on %4 for %5 too")
                  .arg(signal.name, base.name, move.rx, move.tx, move.names.join(", "))
        if (!saveOwn(SignalForm.withSignal(base, signal, module, editingKey), note))
            return false
        editingKey = ""   // saved: the Edit is over
        return true
    }

    function editOwnSignal(key) {
        const s = host.ownSignals.find(x => x.key === key)
        if (s !== undefined) {
            fillForm(SignalForm.fieldsOf(host.ownFile, s))
            editingKey = key
        }
    }

    function duplicateVehicle() {
        const from = host.pickedVehicle
        const text = host.ownFile === null ? "" : (() => {
            const file = Object.assign({}, host.ownFile)
            delete file.notes
            file.name = ownName(host.copyLabel)
            return JSON.stringify(file, null, 2)
        })()
        let doc = VehicleBook.duplicate(host.vehicles, host.copyLabel)
        if (from !== null && from.own !== "") {
            const id = VehicleBook.picked(doc).id
            const r = text === "" ? { ok: false } : Bridge.keepSignalText(text, "", "", id)
            doc = VehicleBook.setPicks(doc, VehicleBook.picked(doc).picks.map(
                      p => p === from.own ? (r.ok ? r.profiles[0] : "") : p).filter(p => p !== ""))
            if (r.ok)
                doc = VehicleBook.setOwn(doc, r.profiles[0])
            ++host.picksPart.storeRev
        }
        changeVehicles(doc)
    }

    function removeOwnSignal(key) {
        const doc = SignalForm.withoutSignal(host.ownFile, key)
        if (doc.signals.length > 0) {
            saveOwn(doc, qsTr("Removed from %1").arg(doc.name))
            return
        }
        host.confirming = "removeOwn:" + host.ownPlace.plugin.sha256
    }

    function forgetVehicles(all) {
        const id = pickedId
        changeVehicles(all ? VehicleBook.forgetAll(host.vehicles) : VehicleBook.forget(host.vehicles))
        if (all)
            Bridge.forgetAllVehicleImports()
        else if (id !== "")
            Bridge.forgetVehicleImports(id)
        ++host.picksPart.storeRev
    }

    function pickVehicle(id) {
        host.confirming = ""
        vinPickNote = ""
        host.saveVehicles(VehicleBook.pick(host.vehicles, id))
        if (host.pickedVehicle !== null && host.pickedVehicle.uri !== "")
            host.connectPart.uriField.text = host.connectFromPart.listConnectUri(host.pickedVehicle.uri)
    }

    function changeVehicles(doc) {
        host.confirming = ""
        host.saveVehicles(doc)
        host.vehiclePickerPart.vehicleLabelField.text = ""
    }

    function rememberPlotting() {
        host.saveVehicles(VehicleBook.rememberPlotting(host.vehicles, Bridge.signalModel.plottedKeys(),
                                                  Bridge.signalModel.unplottedKeys()))
    }

    property string vinPickNote: ""

    function recognizeVehicle() {
        if (!VehicleBook.isAdapterUri(Bridge.currentUri))
            return
        let doc = host.vehicles
        if (doc.salt === "") {
            doc = VehicleBook.copy(doc)
            doc.salt = Bridge.newSalt()
        }
        const r = VehicleBook.recognize(doc, Bridge.vinKey(doc.salt), Bridge.currentUri)
        host.saveVehicles(r.doc)
        vinPickNote = VehicleBook.pickNote(r)
        Bridge.logEvent(VehicleBook.logLine(r))
    }

    readonly property bool idle: !Bridge.connected && !Bridge.connecting && !Bridge.disconnecting
}
