
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    objectName: "settingsSetup"
    required property SettingsPage host
    Layout.fillWidth: true
    spacing: Theme.spacing

    property string note: ""
    property bool noteBad: false
    property string shareNote: ""
    property var review: null
    property var replaceForms: ({})
    readonly property int staying: SetupFile.stays(host.vehicles)
    readonly property bool sessionOn: Bridge.connected || Bridge.connecting

    property bool offer: false
    property bool fromOffer: false
    signal surfaced()
    Settings {
        id: offerStore
        category: "session"
        property bool setupOffered: false
    }

    function fresh() {
        if (host.bookLater || host.vehicles.list.length > 0 || Bridge.plugins().length > 0)
            return false
        const stored = layouts()
        return Object.keys(stored.docs).length === 0 && stored.unread.length === 0
    }
    function markOffered() {
        offerStore.setupOffered = true
        offerStore.sync()
    }
    function offerIfFresh() {
        if (offerStore.setupOffered)
            return false
        offer = fresh()
        if (!offer)
            markOffered()
        return offer
    }
    function answerOffer(yes) {
        offer = false
        markOffered()
        if (!yes || sessionOn)
            return
        fromOffer = true
        openDialog.open()
    }
    function surface() {
        if (!fromOffer)
            return
        fromOffer = false
        surfaced()
    }

    function say(words, bad) {
        note = words
        noteBad = bad === true
    }
    function formWord(f) {
        return f === "phone" ? qsTr("phone") : qsTr("desktop")
    }
    function count(n, one, many) {
        return n === 1 ? one : many.arg(n)
    }
    function layouts() {
        return host.setupLayouts !== null ? host.setupLayouts() : { docs: {}, unread: [] }
    }
    function formsWords(forms) {
        return forms.length === 1 ? qsTr("the %1 layout").arg(formWord(forms[0]))
                                  : qsTr("the %1 and %2 layouts").arg(formWord(forms[0])).arg(formWord(forms[1]))
    }
    function storedForms() {
        const out = {}
        for (const f of Object.keys(layouts().docs))
            out[f] = true
        return out
    }

    function askSave() {
        say("")
        if (host.bookLater) {
            say(qsTr("Not saved: the vehicle list was written by a newer version of Havne"), true)
            return false
        }
        const words = []
        for (const p of Bridge.plugins()) {
            const r = p.ok ? Bridge.pluginExportNote(p.sha256) : null
            if (r !== null && r.ok && r.note !== "")
                words.push(qsTr("%1: %2").arg(p.name).arg(r.note))
        }
        shareNote = words.join("\n")
        if (shareNote === "")
            saveDialog.open()
        return shareNote === ""
    }
    function saveTo(url) {
        shareNote = ""
        const identifies = identifiesBox.checked
        const stored = layouts()
        const forms = stored.docs
        const r = Bridge.saveSetupFile(SetupFile.head(host.vehicles, forms, identifies), url)
        if (!r.ok) {
            say(qsTr("Not saved: %1").arg(r.words), true)
            return false
        }
        const words = [qsTr("Saved the setup: %1, %2 and %3")
                       .arg(count(Object.keys(forms).length, qsTr("1 layout"), qsTr("%1 layouts")))
                       .arg(count(host.vehicles.list.length, qsTr("1 vehicle"), qsTr("%1 vehicles")))
                       .arg(count(r.plugins, qsTr("1 plugin"), qsTr("%1 plugins")))]
        words.push(identifies ? qsTr("It holds the VIN keys and the adapter addresses")
                              : qsTr("It holds no VIN key and no adapter address"))
        if (r.unloaded > 0)
            words.push(count(r.unloaded, qsTr("1 plugin here that doesn't load isn't in the file"),
                             qsTr("%1 plugins here that don't load aren't in the file")))
        if (stored.unread.length > 0)
            words.push(qsTr("This version can't read %1 stored here, so it isn't in the file").arg(formsWords(stored.unread)))
        if (staying > 0)
            words.push(count(staying, qsTr("1 signal file that couldn't be converted stays on this device: Signals lists it with its own Save"),
                             qsTr("%1 signal files that couldn't be converted stay on this device: Signals lists each with its own Save")))
        say(words.join(". ") + ".", r.unloaded > 0 || stored.unread.length > 0)
        return true
    }

    function openFrom(url) {
        const ok = readFrom(url)
        surface()
        return ok
    }
    function readFrom(url) {
        review = null
        if (sessionOn) {
            say(qsTr("Not read: disconnect first, a setup file isn't restored while a session is connected"), true)
            return false
        }
        const r = JSON.parse(JSON.stringify(Bridge.readSetupFile(url)))
        if (!r.ok) {
            say(qsTr("Not read: %1").arg(r.words), true)
            return false
        }
        const p = SetupFile.plan(r, host.vehicles, storedForms())
        if (p.later || host.bookLater) {
            Bridge.dropSetup()
            say(qsTr("Not read: a vehicle list was written by a newer version of Havne"), true)
            return false
        }
        replaceForms = ({})
        say("")
        review = { file: r, plan: p }
        return true
    }
    function cancel() {
        Bridge.dropSetup()
        review = null
    }
    function setReplace(form, on) {
        const next = Object.assign({}, replaceForms)
        next[form] = on
        replaceForms = next
    }

    function pluginLine(p) {
        if (p.ok !== true)
            return { words: qsTr("A plugin that doesn't load here: skipped (%1)").arg(p.words), warn: true }
        const what = qsTr("%1 %2").arg(p.name).arg(p.version)
        if (p.here === "same")
            return { words: qsTr("%1: here already").arg(what), warn: false }
        if (p.here === "other")
            return { words: qsTr("%1: added in the place of %2 here").arg(what).arg(p.hereVersion), warn: true }
        if (p.here === "mine")
            return { words: qsTr("%1: your own %2 is here, which gives way only to a later version of itself; else this one is skipped")
                            .arg(what).arg(p.hereVersion), warn: true }
        return { words: qsTr("%1: added").arg(what), warn: false }
    }
    function vehicleLine(v, salt) {
        if (v.skipped)
            return { words: qsTr("Vehicle %1: skipped, a vehicle here has that label").arg(v.label), warn: true }
        if (!v.keyDropped)
            return { words: qsTr("Vehicle %1: added").arg(v.label), warn: false }
        return { words: salt === "same"
                        ? qsTr("Vehicle %1: added, without its VIN key, which a vehicle here holds").arg(v.label)
                        : qsTr("Vehicle %1: added, without its VIN key, which this install's keys can't match: it learns the car again at its next connect").arg(v.label),
                 warn: true }
    }
    function reviewLines(r) {
        if (r === null)
            return []
        const p = r.plan
        const lines = p.plugins.map(x => pluginLine(x)).concat(p.vehicles.map(v => vehicleLine(v, p.salt)))
        if (p.unread > 0)
            lines.push({ words: count(p.unread, qsTr("1 vehicle in the file can't be read, a bad entry or a repeated id: skipped"),
                                      qsTr("%1 vehicles in the file can't be read, bad entries or repeated ids: skipped")),
                         warn: true })
        for (const l of p.layouts) {
            if (l.problem !== "" && l.problem !== "dropped")
                lines.push({ words: qsTr("The %1 layout: skipped, this version can't read it").arg(formWord(l.form)), warn: true })
            else if (!l.stored)
                lines.push({ words: qsTr("The %1 layout: added").arg(formWord(l.form)), warn: false })
        }
        if (r.file.identifies !== true)
            lines.push({ words: qsTr("The file holds no VIN key and no adapter address"), warn: false })
        if (p.talkers > 0)
            lines.push({ words: qsTr("Which plugin talks is asked again on the vehicle's card"), warn: false })
        if (p.baselines > 0)
            lines.push({ words: qsTr("Baselines aren't restored: pick them again under Recordings"), warn: false })
        if (p.unmigrated > 0)
            lines.push({ words: qsTr("Records of signal files that weren't moved aren't restored"), warn: false })
        lines.push({ words: qsTr("No consent or unlock comes with it: a plugin whose code talks asks again at its connect"), warn: false })
        return lines
    }

    function restore() {
        const r = review
        if (r === null)
            return false
        if (sessionOn) {
            say(qsTr("Not restored: disconnect first"), true)
            return false
        }
        const fresh = SetupFile.plan(r.file, host.vehicles, storedForms())
        const shape = p => JSON.stringify({ vehicles: p.vehicles, salt: p.salt, layouts: p.layouts })
        if (shape(fresh) !== shape(r.plan)) {
            replaceForms = ({})
            review = { file: r.file, plan: fresh }
            say(qsTr("Not restored yet: the vehicles or layouts here changed since the file was read. Check the review again"), true)
            return false
        }
        const landed = JSON.parse(JSON.stringify(Bridge.restoreSetupPlugins(r.plan.ids)))
        if (!landed.ok) {
            say(qsTr("Not restored: %1").arg(landed.words), true)
            return false
        }
        review = null
        let gone = []
        for (const x of landed.plugins) {
            if (x.ok === true && Array.isArray(x.replacedProfiles))
                gone = gone.concat(x.replacedProfiles)
        }
        const book = gone.length > 0 ? VehicleBook.dropVinMatches(host.vehicles, gone) : host.vehicles
        const applied = SetupFile.apply(r.file, book, r.plan, landed.plugins)
        host.saveVehicles(applied.doc)
        ++host.picksPart.storeRev
        const docs = SetupFile.layoutsToRestore(r.file, r.plan, replaceForms)
        const put = host.restoreLayouts !== null ? host.restoreLayouts(docs) : { done: 0, full: [] }
        const forms = put.done
        const added = r.plan.vehicles.filter(v => !v.skipped).length
        const kept = landed.plugins.filter(x => x.ok).length
        const words = [qsTr("Restored %1, %2 and %3")
                       .arg(count(kept, qsTr("1 plugin"), qsTr("%1 plugins")))
                       .arg(count(added, qsTr("1 vehicle"), qsTr("%1 vehicles")))
                       .arg(count(forms, qsTr("1 layout"), qsTr("%1 layouts")))]
        const refused = landed.plugins.filter(x => !x.ok)
        if (refused.length > 0)
            words.push(qsTr("Not restored: %1").arg(refused.map(x => x.words).join("; ")))
        if (applied.dropped.length > 0)
            words.push(qsTr("Left out, as no plugin here answers them: %1")
                       .arg(applied.dropped.map(d => qsTr("%1's %2").arg(d.label).arg(d.profile)).join(", ")))
        if (put.full.length > 0)
            words.push(qsTr("Not restored: %1, its gauges would name more plugins than a layout lists, which is %2 plugins in %3 bytes at most")
                       .arg(formsWords(put.full)).arg(DashboardBook.maxFiles).arg(DashboardBook.fileKeysBytes))
        say(words.join(". ") + ".", refused.length > 0 || applied.dropped.length > 0 || put.full.length > 0)
        return true
    }

    Label {
        textFormat: Text.PlainText
        text: qsTr("Setup file")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Label {
        textFormat: Text.PlainText
        objectName: "setupHint"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("One file with the dashboards, the vehicles and the plugins, kept where you choose, so a reinstall or another device gets them back. It holds no VIN, recording, log, consent or unlock.")
        color: Theme.textDim
    }
    ThemedCheckBox {
        id: identifiesBox
        objectName: "setupIdentifies"
        text: qsTr("Include what identifies my car and adapter")
        Layout.fillWidth: true
    }
    Label {
        textFormat: Text.PlainText
        objectName: "setupStays"
        visible: root.staying > 0
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: root.count(root.staying, qsTr("1 signal file that couldn't be converted isn't in the file: it stays on this device, and Signals lists it with its own Save"),
                         qsTr("%1 signal files that couldn't be converted aren't in the file: they stay on this device, and Signals lists each with its own Save"))
        color: Theme.textDim
    }
    Label {
        textFormat: Text.PlainText
        objectName: "setupShareNote"
        visible: root.shareNote !== ""
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: root.shareNote
        color: Theme.warning
    }
    Flow {
        Layout.fillWidth: true
        spacing: Theme.spacing
        ThemedButton {
            objectName: "setupSave"
            visible: root.shareNote === ""
            enabled: root.review === null
            text: qsTr("Save setup…")
            onClicked: root.askSave()
        }
        ThemedButton {
            objectName: "setupSaveAnyway"
            visible: root.shareNote !== ""
            text: qsTr("Save setup…")
            onClicked: saveDialog.open()
        }
        ThemedButton {
            objectName: "setupSaveCancel"
            visible: root.shareNote !== ""
            flat: true
            text: qsTr("Cancel")
            onClicked: root.shareNote = ""
        }
        ThemedButton {
            objectName: "setupRestore"
            visible: root.review === null
            enabled: !root.sessionOn
            text: qsTr("Restore setup…")
            onClicked: openDialog.open()
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "setupDisconnect"
        visible: root.sessionOn && root.review === null
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("Restore waits for the session to end")
        color: Theme.textDim
    }

    ColumnLayout {
        objectName: "setupReview"
        visible: root.review !== null
        Layout.fillWidth: true
        spacing: 2
        Label {
            textFormat: Text.PlainText
            text: qsTr("What the file would restore")
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Repeater {
            model: root.reviewLines(root.review)
            Label {
                required property var modelData
                required property int index
                textFormat: Text.PlainText
                objectName: "setupLine_" + index
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: modelData.words
                color: modelData.warn ? Theme.warning : Theme.textDim
            }
        }
        Repeater {
            model: root.review === null ? [] : root.review.plan.layouts.filter(l => l.stored && (l.problem === "" || l.problem === "dropped"))
            ThemedCheckBox {
                required property var modelData
                objectName: "setupReplace_" + modelData.form
                Layout.fillWidth: true
                text: qsTr("Replace the %1 layout here with the file's").arg(root.formWord(modelData.form))
                checked: root.replaceForms[modelData.form] === true
                onToggled: root.setReplace(modelData.form, checked)
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacing
            ThemedButton {
                objectName: "setupConfirm"
                enabled: !root.sessionOn
                text: qsTr("Restore")
                onClicked: root.restore()
            }
            ThemedButton {
                objectName: "setupCancel"
                flat: true
                text: qsTr("Cancel")
                onClicked: root.cancel()
            }
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "setupNote"
        visible: root.note !== ""
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: root.note
        color: root.noteBad ? Theme.warning : Theme.textDim
    }

    DocumentSaveDialog {
        id: saveDialog
        objectName: "setupSaveDialog"
        defaultSuffix: "json"
        nameFilters: [qsTr("Setup files (*.json)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        currentFile: currentFolder.toString().replace(/\/$/, "") + "/" + SetupFile.fileName
        onAccepted: root.saveTo(saveDialog.selectedFile)
        onRejected: root.shareNote = ""
        onFailed: words => root.say(words, true)
    }
    DocumentOpenDialog {
        id: openDialog
        objectName: "setupOpenDialog"
        nameFilters: [qsTr("Setup files (*.json)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: root.openFrom(openDialog.selectedFile)
        onRejected: root.fromOffer = false
        onFailed: words => {
            root.say(words, true)
            root.surface()
        }
    }
}
