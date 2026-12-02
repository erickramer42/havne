// File/layer: tests/qml/tst_settings.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.settings (test_qml)

import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsOwn"

    // The visible buttons under item, by their size. Only what has down
    // and checkable is measured (a Button, CheckBox or Switch): a MouseArea
    // row or a TapHandler is not
    function buttonsUnder(item, out) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible)
                continue
            // A button, or a ComboBox, which has no checkable
            if (child.down !== undefined
                    && (child.checkable !== undefined || child.popup !== undefined))
                out.push(child)
            buttonsUnder(child, out)
        }
        return out
    }

    // ---- The one store's list and Import (ADR-0064) ----

    // A signal file of one DID on the engine ECU; with obd2, one that
    // reads all of obd2 too
    function signalFileText(name, did, obd2) {
        const doc = {
            havne_signals: 1, name: name, source: { name: "t" },
            ecus: [{ id: "pcm", rx: "7E8" }],
            signals: [{ key: "a", name: "A", read: { service: "22", number: did || "D100" },
                        field: { byte: 0, bits: 8 } }]
        }
        if (obd2)
            doc.extends = "obd2"
        return JSON.stringify(doc)
    }

    // A signal file read through Import and kept as a new plugin
    function importFile(page, fileName, name, did, obd2) {
        const url = Harness.writeScratchFile(fileName, signalFileText(name, did, obd2))
        verify(url.toString() !== "", "the scratch file is written")
        return page.importPart.importFile(url) && page.importPart.keepPending("", "")
    }

    // The example plugin's package read through Import, under version
    // when given
    function importExample(page, version) {
        const url = version === undefined
            ? Harness.writeExamplePlugin("example-sim.havne-plugin.json")
            : Harness.writeExamplePlugin("example-sim-" + version + ".havne-plugin.json", version)
        verify(url.toString() !== "", "the example plugin is packed")
        return page.importPart.importFile(url)
    }

    // The list's row for a profile: what the page holds, and its item
    function rowData(page, profile) {
        const r = page.picksPart.variantRows.find(e => e.profile === profile)
        verify(r !== undefined, profile + " is listed")
        return r
    }

    function rowOf(page, profile) {
        const i = page.picksPart.variantRows.findIndex(e => e.profile === profile)
        verify(i >= 0, profile + " is listed")
        return find(page, "signalRow_" + i)
    }

    // A press on a row: picked for the vehicle, or its pick undone
    function pressRow(page, profile) {
        const b = find(rowOf(page, profile), "rowPick")
        verify(b.enabled, "the row takes a press")
        b.clicked()
    }

    // ---- An OBDb set imported (ADR-0051's appendix of 2026-11-06, ADR-0064 Q3) ----

    // The OBDb fixture read through Import under the year typed
    function obdbRead(page, year) {
        if (!page.importPart.importFile(Harness.obdbFixture))
            return false
        if (year !== "") {
            find(page, "obdbYearField").text = ""   // a year typed, even the one a VIN gave
            find(page, "obdbYearField").text = year
        }
        return page.importPart.obdbReport !== null
    }

    // The Signals page's states on a phone (qml.md's density): at 384 x
    // 832 every button is a touch's size, and at 320 px, the narrowest
    // phone, nothing lies past the column
    function test_theSignalsPagesStatesFitAPhone_data() {
        return [{ tag: "list" }, { tag: "open row" }, { tag: "copy" }, { tag: "import panel" },
                { tag: "obdb report" }, { tag: "export note" }, { tag: "confirm" },
                { tag: "missing pick" }, { tag: "not moved" }]
    }

    function test_theSignalsPagesStatesFitAPhone(data) {
        Theme.compact = true
        Theme.dense = true
        if (data.tag === "not moved") {
            const book = VehicleBook.change(VehicleBook.add(VehicleBook.empty(), "W".repeat(40)), v => {
                v.unmigrated = [{ sha256: "a".repeat(64), name: "A file's name as long as a name may be",
                                  words: "line 12, column 40: the words a loader gives, at their length" }]
            })
            book.unmigrated = [{ sha256: "b".repeat(64), name: "Loose", words: "w", kept: false }]
            storedVehicles.setValue("book", VehicleBook.serialize(book))
            storedVehicles.sync()
        }
        const page = createPage(true)
        page.width = 384
        page.height = 832
        if (page.pickedVehicle === null) {
            find(page, "vehicleLabelField").text = "W".repeat(40)
            press(page, "vehicleNew")
        }
        verify(importExample(page))
        verify(importFile(page, "long.json", "A plugin of the user's own with a name that wraps"))
        const own = page.picksPart.ownPlugins[0]
        const theirs = "plugin.example-sim.my2019"
        if (data.tag === "open row") {
            page.rowActionsPart.openRow = theirs
        } else if (data.tag === "copy") {
            page.rowActionsPart.openRow = theirs
            page.rowActionsPart.copyShown = true
        } else if (data.tag === "import panel") {
            verify(page.importPart.importFile(Harness.writeScratchFile("track.json", signalFileText("Track day", "D101"))))
            page.importPart.importInto = own.sha256
        } else if (data.tag === "obdb report") {
            verify(obdbRead(page, "2021"))
        } else if (data.tag === "export note") {
            verify(obdbRead(page, "2021"))
            verify(page.importPart.keepObdb())
            const obdb = page.picksPart.pluginList.find(p => p.obdb)
            page.rowActionsPart.openRow = obdb.profiles[0]
            verify(page.rowActionsPart.exportWaits(obdb.sha256))
        } else if (data.tag === "confirm") {
            page.rowActionsPart.askRemovePlugin(own.sha256)
            verify(page.rowActionsPart.confirmingPlugin() !== null)
        } else if (data.tag === "missing pick") {
            page.saveVehicles(VehicleBook.setPicks(page.vehicles,
                                                   page.picksPart.picks.concat(["plugin.gone-from-the-store.base"])))
        }
        page.open("signals")
        const shown = find(page, "settingsSignalsPage")
        verify(shown.visible, "Signals shows")
        const column = find(page, "settingsSignalsPageColumn")
        waitForPolish(column)
        const buttons = buttonsUnder(shown, [])
        verify(buttons.length > 2, "buttons to measure")
        for (const b of buttons) {
            const o = b.mapToItem(null, 0, 0)
            const e = b.mapToItem(null, b.width, b.height)
            const name = b.objectName !== "" ? b.objectName : b.text
            verify(e.y - o.y >= 48 - 0.5, name + " is " + (e.y - o.y) + " tall")
            verify(e.x - o.x >= 48 - 0.5, name + " is " + (e.x - o.x) + " wide")
        }
        page.width = 320
        tryCompare(column, "width", 320 - 2 * Theme.pageMargin)
        waitForPolish(column)
        tryVerify(() => pastTheEdge(column, column, []).length === 0, 2000)
        compare(pastTheEdge(column, column, []).join("; "), "", "nothing past the column at 320")
    }

    // What the store holds for a vehicle goes with it: after Forget a
    // plugin imported for it is no longer first for a vehicle that takes
    // its id, and the plugins themselves stay
    function test_forgetReleasesWhatWasImportedForTheVehicle() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importFile(page, "extras.json", "Extras"))
        compare(page.picksPart.pluginList[0].importedFor, "v1")
        press(page, "vehicleDuplicate")
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base"], "Duplicate copies the picks")
        verify(rowData(page, "plugin.extras.base").forCar, "the copy picks it")
        pressRow(page, "plugin.extras.base")
        verify(!rowData(page, "plugin.extras.base").forCar, "imported for the first, not the copy")
        press(page, "vehicleForget")
        press(page, "vehicleConfirm")
        page.ownPart.pickVehicle("v1")
        pressRow(page, "plugin.extras.base")
        compare(page.picksPart.picks, ["obd2"])
        verify(rowData(page, "plugin.extras.base").forCar, "imported for this one, picked or not")
        press(page, "vehicleForget")
        press(page, "vehicleConfirm")
        compare(page.vehicles.list.length, 0)
        compare(page.picksPart.pluginList.length, 1, "the plugin stays")
        compare(page.picksPart.pluginList[0].importedFor, "", "but is no vehicle's import")
        verify(find(rowOf(page, "plugin.extras.base"), "rowUnused").visible)

        press(page, "vehicleNew")
        verify(obdbRead(page, ""))
        press(page, "obdbKeep")
        compare(page.picksPart.pluginList.filter(p => p.importedFor !== "").length, 1)
        press(page, "vehicleForgetAll")
        press(page, "vehicleConfirm")
        compare(page.picksPart.pluginList.length, 2, "Forget all keeps the plugins")
        compare(page.picksPart.pluginList.filter(p => p.importedFor !== "").length, 0)
        verify(findChild(page, "profile_plugin.extras.base") === null, "no vehicle, no pick offered")
    }

    // A pick's profile is its vehicle's: a pick of another vehicle, or
    // New, puts the field back to Default (its connection kept), so it
    // never connects, and is remembered, with the last one's signals; a
    // built-in profile stays
    function test_aPickLeavesAnotherVehiclesProfileBehind() {
        const page = createPage()
        press(page, "vehicleNew")
        const first = page.pickedVehicle.id
        verify(importFile(page, "extras.json", "Extras"))
        find(page, "uriField").text = "mock://demo"
        page.uriPart.chooseProfile("plugin.extras.base")
        compare(find(page, "uriField").text, "mock://demo?profile=plugin.extras.base")
        press(page, "vehicleNew")
        compare(find(page, "uriField").text, "mock://demo", "New: Default")
        compare(page.uriPart.profileChoice, "default")

        const second = page.pickedVehicle.id
        press(page, "vehicle_" + first)
        page.uriPart.chooseProfile("plugin.extras.base")
        press(page, "vehicleDuplicate")
        verify(page.pickedVehicle.id !== first && page.pickedVehicle.id !== second)
        compare(find(page, "uriField").text, "mock://demo?profile=plugin.extras.base",
                "the copy has the pick: its profile stays")
        press(page, "vehicle_" + second)
        compare(find(page, "uriField").text, "mock://demo", "another's goes")

        page.uriPart.chooseProfile("raw")
        press(page, "vehicle_" + first)
        compare(find(page, "uriField").text, "mock://demo?profile=raw", "a built-in stays")
    }

    // A copy's own signals are its own: its own file is copied under a
    // name of its own, so each vehicle's Save goes ahead (one file to a
    // profile); and a label used again gets an own file named apart
    function test_eachVehiclesOwnSignalsSaveApart() {
        const page = createPage()
        press(page, "vehicleNew")
        const first = page.pickedVehicle.id
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        press(page, "vehicleDuplicate")
        verify(page.pickedVehicle.id !== first)
        verify(page.pickedVehicle.own !== "" && page.pickedVehicle.own !== VehicleBook.find(page.vehicles, first).own,
               "the copy's own file is a copy")
        compare(page.pickedVehicle.own, "plugin.vehicle-1-copy-signals.base")
        compare(page.ownFile.name, "Vehicle 1 (copy) signals")
        compare(page.ownSignals.map(s => s.key), ["trans_temp"])
        typeSignal(page, "Gear", "D101")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.length, 2)

        press(page, "vehicle_" + first)
        compare(page.ownSignals.map(s => s.key), ["trans_temp"], "the first is as it was")
        typeSignal(page, "Fluid Pressure", "D102")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.length, 2)

        // Renamed, its label is free for New, whose own file is named apart
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleRename")
        press(page, "vehicleNew")
        compare(page.pickedVehicle.label, "Vehicle 1")
        typeSignal(page, "Oil Temp", "D103")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownFile.name, "Vehicle 1 signals")
        compare(page.pickedVehicle.own, "plugin.vehicle-1-signals-2.base", "an id of its own")
    }

    // The form and the section's words are the picked vehicle's: a pick or
    // New starts them afresh, an Edit's signal never lands in another
    // vehicle, and a question asked about one goes with it
    function test_aPickStartsTheFormAndNotesAfresh() {
        const page = createPage()
        press(page, "vehicleNew")
        const first = page.pickedVehicle.id
        const bad = Harness.writeScratchFile("bad.json", signalFileText("Bad").replace("bits", "bitz"))
        verify(!(page.importPart.importFile(bad) && page.importPart.keepPending("", "")))
        verify(find(page, "signalProblem").text !== "")
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        press(page, "vehicleNew")
        compare(find(page, "signalProblem").text, "", "the other vehicle's refusal goes")
        const second = page.pickedVehicle.id

        press(page, "vehicle_" + first)
        press(page, "ownEdit_0")
        compare(find(page, "formName").text, "Trans Temp")
        press(page, "vehicle_" + second)
        compare(find(page, "formName").text, "", "the Edit stays with its vehicle")
        compare(page.ownPart.editingKey, "")

        press(page, "vehicle_" + first)
        press(page, "ownRemove_0")
        verify(page.confirming !== "", "asked")
        page.saveVehicles(VehicleBook.pick(page.vehicles, second))   // as a car recognized
        compare(page.confirming, "", "the question goes with the pick")
    }

    // Edit then a new name renames the signal under the key it has; a new
    // signal whose name makes a key a saved one keeps gets a key of its
    // own, never the other's place; the same name again replaces, as
    // designed; and an Edit can't take another saved signal's name
    function test_anEditKeepsTheKeyAndAKeyIsNeverTakenTwice() {
        const page = createPage()
        press(page, "vehicleNew")
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        press(page, "ownEdit_0")
        find(page, "formName").text = "Trans Fluid Temp"
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.map(s => s.name), ["Trans Fluid Temp"])
        compare(page.ownSignals.map(s => s.key), ["trans_temp"], "renamed, the key it was saved with")
        compare(page.ownPart.editingKey, "", "the Edit is over")

        // The name the first was saved under, typed for a new signal
        page.ownPart.clearForm()
        typeSignal(page, "Trans Temp", "D100")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.map(s => s.key), ["trans_temp", "trans_temp_2"])
        compare(page.ownSignals.map(s => s.read.number), ["1E1C", "D100"], "neither saved over")

        page.ownPart.clearForm()
        typeSignal(page, "Boost (psi)", "D101")
        press(page, "formSave")
        page.ownPart.clearForm()
        typeSignal(page, "Boost psi", "D102")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.map(s => s.key), ["trans_temp", "trans_temp_2", "boost_psi", "boost_psi_2"])
        page.ownPart.clearForm()
        typeSignal(page, "Boost (psi)", "D103")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.ownSignals.map(s => s.read.number), ["1E1C", "D100", "D103", "D102"],
                "the same name replaces")
        compare(page.ownSignals[2].key, "boost_psi")

        // The loaded variant has the keys the form kept
        compare(Bridge.profileSignals("mock://?profile=" + page.pickedVehicle.own).map(r => r.ref)
                    .filter(r => r.startsWith("key:")).sort(),
                ["key:boost_psi", "key:boost_psi_2", "key:trans_temp", "key:trans_temp_2"])

        // An Edit renamed to another saved signal's name is refused
        press(page, "ownEdit_0")
        find(page, "formName").text = "Boost psi"
        press(page, "formSave")
        compare(find(page, "formProblem").text, "Boost psi is saved already: give this one another name")
        compare(page.ownSignals.map(s => s.name),
                ["Trans Fluid Temp", "Trans Temp", "Boost (psi)", "Boost psi"])
    }

    // A Dashboard gauge names a form signal by its key (ADR-0057), so it
    // reads on after the signal is renamed
    function test_aGaugeBoundToAFormSignalReadsOnAfterItsRename() {
        const page = createPage()
        press(page, "vehicleNew")
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        const own = page.pickedVehicle.own
        const uri = "mock://demo?profile=" + own

        const dash = createTemporaryObject(dashComponent, testCase.Window.window.contentItem)
        const doc = DashboardBook.builtIn("desktop")
        doc.pages = [{ name: "Own", cells: [
            { kind: "digital", w: 2, h: 4, label: "Fluid temp", refs: ["key:trans_temp"], unit: "",
              options: {} }] }]
        dash.doc = doc
        const hub = createTemporaryObject(hubComponent, testCase)
        const gauge = gaugeLabeled(dash, "Fluid temp")
        verify(gauge, "the cell draws a gauge")

        compare(Bridge.connectSession(uri), "")
        tryVerify(() => gauge.hasValue, 5000, "the gauge reads the signal")
        compare(hub.byRef["key:trans_temp"].name, "Trans Temp")
        Bridge.disconnectSession()
        tryVerify(() => page.ownPart.idle, 5000, "the session ends")

        press(page, "ownEdit_0")
        find(page, "formName").text = "Transmission fluid temperature"
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.pickedVehicle.own, own, "the same variant")

        compare(Bridge.connectSession(uri), "")
        tryVerify(() => hub.byRef["key:trans_temp"] !== undefined
                        && hub.byRef["key:trans_temp"].name === "Transmission fluid temperature", 5000,
                  "the renamed signal under its key")
        tryVerify(() => gauge.hasValue, 5000, "the gauge reads on")
        verify(gauge.note !== "not in profile", gauge.note)
    }

    // The page's gauge (a GaugeBase item) of that label, null for none
    function gaugeLabeled(within, label) {
        for (let i = 0; i < within.children.length; ++i) {
            const child = within.children[i]
            if (child.label === label && child.note !== undefined && child.valueText !== undefined)
                return child
            const found = gaugeLabeled(child, label)
            if (found !== null)
                return found
        }
        return null
    }

    // A Read once's reply shows only on the vehicle it was asked for
    function test_aReadOncesReplyShowsOnlyOnItsVehicle() {
        const page = createPage()
        press(page, "vehicleNew")
        const reply = { ok: true, request: "22 1E 1C", reply: "62 1E 1C 12 34",
                        value: "4660", nrc: 0, words: "" }
        page.ownPart.readOnceFor = "another vehicle"
        Bridge.readOnceResult(reply)
        compare(page.ownPart.readResult, null, "asked for another vehicle")
        page.ownPart.readOnceFor = page.ownPart.pickedId
        Bridge.readOnceResult(reply)
        compare(page.ownPart.readResult.reply, "62 1E 1C 12 34")
    }

    // One request ID to a module: a Save whose typed one differs moves the
    // module's other signals, and its note names them; a blank one keeps
    // the module's
    function test_aModulesRequestIdMovesItsSignalsAndSaysSo() {
        const page = createPage()
        press(page, "vehicleNew")
        typeSignal(page, "Gear", "D101")
        find(page, "formRx").text = "7E9"
        find(page, "formTx").text = ""
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(find(page, "formNote").text, "Gear saved in Vehicle 1 signals")
        typeSignal(page, "Oil", "D102")
        find(page, "formRx").text = "7E9"
        find(page, "formTx").text = "7E2"
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(find(page, "formNote").text, "Oil saved in Vehicle 1 signals; 7E9 asks on 7E2 for Gear too")
        compare(page.ownFile.ecus.map(e => e.tx), ["7E2"])
        typeSignal(page, "Pressure", "D103")
        find(page, "formRx").text = "7E9"
        find(page, "formTx").text = ""
        press(page, "formSave")
        compare(find(page, "formNote").text, "Pressure saved in Vehicle 1 signals")
        compare(page.ownFile.ecus.map(e => e.tx), ["7E2"], "blank keeps the module's")
    }

    // ---- The vehicle's own signals (ADR-0051's form) ----

    function typeSignal(page, name, number, bits) {
        find(page, "formName").text = name
        find(page, "formNumber").text = number
        if (bits !== undefined)
            find(page, "formBits").text = bits
    }

    function signalsRow(page) {
        return page.pageList.find(r => r.key === "signals")
    }

    function profileOf(uri) {
        const m = /[?&]profile=([^&]*)/.exec(uri)
        return m === null ? "" : m[1]
    }

    function test_theRowReadsTheVehiclesSet() {
        const page = createPage()
        press(page, "vehicleNew")
        compare(page.pickedVehicle.picks, ["obd2"])
        const field = find(page, "uriField")
        field.text = "elm327://COM9"
        compare(page.uriPart.profiles.map(p => p.name), ["default", "raw", "uds-generic"],
                "obd2 alone is what Default reads on an adapter")

        verify(importFile(page, "plus.json", "Plus", "D100", true))
        compare(page.picksPart.picks, ["obd2", "plugin.plus.base"])
        const set = page.picksPart.together
        compare(set.reads, "merged")
        verify(set.profile.startsWith("merged."), set.profile)
        compare(page.uriPart.profiles.map(p => p.name), ["default", set.profile, "raw", "uds-generic"])
        compare(find(page, "signalNote").text, "Plus 1.0.0 added: picked for Vehicle 1")
        compare(field.text, "elm327://COM9?profile=" + set.profile, "a pick under Default is read at once")
        const button = find(page, "profile_" + set.profile)
        compare(button.text, "Vehicle 1")
        verify(button.checked)
        compare(find(page, "profileHint").text,
                "obd2's standard signals and those of the plugin picked for Vehicle 1, read together")

        field.text = "elm327://COM9"
        verify(find(page, "profile_default").checked)
        compare(find(page, "profileHint").text,
                "Plain OBD-II, without the signals picked for Vehicle 1; choose Vehicle 1 to read them")
        verify(signalsRow(page).summary.endsWith("(Default reads plain OBD-II)"), signalsRow(page).summary)

        page.uriPart.chooseProfile(set.profile)
        verify(importFile(page, "more.json", "More", "D101", true))
        compare(find(page, "signalNote").text, "More 1.0.0 added: picked for Vehicle 1")
        const next = page.picksPart.together.profile
        verify(next !== set.profile, "a new pick is a new set")
        compare(field.text, "elm327://COM9?profile=" + next, "the field follows the vehicle's set")
        compare(page.uriPart.profiles.map(p => p.name), ["default", next, "raw", "uds-generic"])

        field.text = "mock://demo"
        verify(find(page, "profileHint").text.startsWith("Default reads OBD-II values"))
        verify(!signalsRow(page).summary.includes("Default reads"))
    }

    // Default is obd2 on an adapter already; a CAN interface that sends
    // reads the set, a listening one listens; a refused set refuses
    function test_aListConnectAddsTheVehiclesSet() {
        const page = createPage()
        page.canInterfaces = [{ name: "vcan0", kind: "vcan", up: true },
                              { name: "can0", kind: "can", up: true }]
        press(page, "vehicleNew")
        const from = page.connectFromPart
        compare(from.listConnectUri("elm327://COM5"), "elm327://COM5")
        compare(from.listConnectUri("socketcan://vcan0"), "socketcan://vcan0?profile=obd2")
        compare(from.listProfileWord("socketcan://vcan0"), "obd2")
        compare(from.listConnectUri("socketcan://can0"), "socketcan://can0")

        verify(importFile(page, "plus.json", "Plus", "D100", true))
        const set = page.picksPart.together.profile
        compare(from.listConnectUri("elm327://COM5"), "elm327://COM5?profile=" + set)
        compare(from.listConnectUri("socketcan://vcan0"), "socketcan://vcan0?profile=" + set)
        compare(from.listConnectUri("socketcan://can0"), "socketcan://can0")
        compare(from.listConnectUri("elm327://COM5?profile=raw"), "elm327://COM5?profile=raw")
        compare(from.listConnectUri("mock://demo"), "mock://demo")
        compare(from.connectProfileWords["socketcan://vcan0"], "Vehicle 1")

        page.saveVehicles(VehicleBook.setPicks(page.vehicles, ["obd2", "plugin.gone.base"]))
        compare(page.picksPart.together.reads, "refused")
        const words = page.picksPart.together.words
        verify(words.includes("plugin.gone.base") || words.includes("gone"), words)
        from.connectFromList("elm327://COM5")
        verify(!Bridge.connecting && !Bridge.connected, "nothing connects")
        compare(page.connectPart.errorLabel.text, words)
        verify(page.connectPart.errorLabel.visible)
        compare(from.setRefusal("elm327://COM5?profile=raw"), "", "a profile named reads as named")
    }

    // A kept merged name reads as the vehicle's set now, never dropped
    function test_aKeptListeningAddressKeepsItsSet() {
        const page = createPage()
        page.canInterfaces = [{ name: "can0", kind: "can", up: true }]
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100", true))
        const set = page.picksPart.together.profile
        const from = page.connectFromPart
        const kept = "socketcan://can0?profile=merged.0123456789abcdef"
        compare(from.listAddress(kept), kept)
        compare(from.listConnectUri(kept), "socketcan://can0?profile=" + set)
        compare(from.listProfileWord(kept), "Vehicle 1")
        compare(from.listConnectUri("mock://demo?profile=merged.0123456789abcdef"),
                "mock://demo?profile=merged.0123456789abcdef", "a typed mock reads as typed")

        const typed = "mock://demo?profile=" + set
        from.requestConnect(typed)
        tryVerify(() => Bridge.connected, 5000)
        compare(Bridge.currentUri, typed)
    }

    function test_theExportNeverListsObd2AsNotInTheStore() {
        const page = createPage()
        press(page, "vehicleNew")
        const dash = createTemporaryObject(dashComponent, testCase.parent)
        dash.vehicles = page.vehicles
        compare(VehicleBook.picked(dash.vehicles).picks, ["obd2"])
        const url = Harness.writeScratchFile("together-layout.json", "")
        verify(dash.layoutFilePart.exportLayoutTo(url), dash.layoutFilePart.layoutNote)
        verify(!dash.layoutFilePart.layoutNote.includes("aren't in the store"), dash.layoutFilePart.layoutNote)
    }

    function partOf(page, i) {
        return find(page, "togetherPart_" + i)
    }

    function test_obd2sRowAlwaysShowsAndUnpicksToModules() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(find(page, "settingsTogether").visible)
        compare(page.picksPart.together.reads, "obd2")
        compare(find(page, "togetherHeading").text, "Read together for Vehicle 1")
        compare(find(page, "togetherObd2Words").text, "the base: obd2's standard signals, read beside every plugin's")
        const pick = find(page, "togetherObd2Pick")
        compare(pick.text, "Unpick")
        verify(pick.enabled)
        page.uriPart.chooseProfile("obd2")
        page.picksPart.signalProblem = "a problem"
        page.picksPart.signalNote = "a note"
        pick.clicked()
        compare(page.picksPart.picks, [])
        compare(page.uriPart.profileChoice, "default", "unpicking the field's profile reads Default")
        compare(page.picksPart.signalProblem, "")
        compare(page.picksPart.signalNote, "")
        compare(page.picksPart.together.base, "modules")
        verify(find(page, "togetherObd2").visible, "the row stays")
        compare(find(page, "togetherObd2Words").text, "Unpicked: its signals aren't read; the emissions codes still are")
        verify(find(page, "togetherNothing").visible)
        compare(pick.text, "Pick")
        pick.clicked()
        compare(page.picksPart.picks, ["obd2"])
        verify(!find(page, "togetherNothing").visible)
    }

    function test_obd2sUnpickIsDisabledWhileAPartExtendsIt() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100", true))
        const pick = find(page, "togetherObd2Pick")
        verify(!pick.enabled)
        compare(find(page, "togetherObd2Why").text, "read under Plus, which extends it")
        page.saveVehicles(VehicleBook.setPicks(page.vehicles, ["plugin.plus.base"]))
        compare(page.picksPart.together.base, "obd2", "the part brings obd2 in")
        compare(find(page, "togetherObd2Words").text, "the base: obd2's standard signals, read beside every plugin's")
        compare(pick.text, "Pick")
        verify(pick.enabled, "it can always be picked back")
    }

    function test_aMoveReordersThePicksAndKeepsTheFocus() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100"))
        verify(importFile(page, "more.json", "More", "D101"))
        compare(page.picksPart.picks, ["obd2", "plugin.plus.base", "plugin.more.base"])
        compare(find(partOf(page, 0), "togetherPartTitle").text, "Plus 1.0.0")
        verify(!find(partOf(page, 0), "togetherUp").enabled)
        verify(!find(partOf(page, 1), "togetherDown").enabled)
        const down = find(partOf(page, 0), "togetherDown")
        down.forceActiveFocus()
        down.clicked()
        compare(page.picksPart.picks, ["obd2", "plugin.more.base", "plugin.plus.base"])
        compare(find(partOf(page, 0), "togetherPartTitle").text, "More 1.0.0")
        compare(find(partOf(page, 1), "togetherPartTitle").text, "Plus 1.0.0")
        verify(find(partOf(page, 1), "togetherUp").activeFocus, "the focus goes with the moved row")
        find(partOf(page, 1), "togetherUp").clicked()
        compare(page.picksPart.picks, ["obd2", "plugin.plus.base", "plugin.more.base"])
        verify(find(partOf(page, 0), "togetherDown").activeFocus)
    }

    function test_theOwnVariantSitsLastWithNoMove() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(page.ownPart.saveOwn(JSON.parse(signalFileText("Mine", "D200")), ""))
        const own = page.pickedVehicle.own
        verify(own !== "")
        verify(importFile(page, "plus.json", "Plus", "D100"))
        compare(page.picksPart.picks, ["obd2", own, "plugin.plus.base"])
        const parts = page.picksPart.together.parts
        compare(parts.map(p => p.profile), ["plugin.plus.base", own], "the own variant is merged last")
        const mine = partOf(page, 1)
        verify(find(mine, "togetherPartWords").text.endsWith(
            " · yours: your signals replace a plugin's of the same name; obd2's standard signals are read beside yours"))
        verify(!find(mine, "togetherUp").visible && !find(mine, "togetherDown").visible)
        verify(!find(partOf(page, 0), "togetherDown").enabled, "the last plugin before the own one")
        compare(VehicleBook.movePick(page.vehicles, own, -1), page.vehicles)
    }

    function test_notesFoldByKindAndOpen() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100"))
        verify(importFile(page, "same.json", "Same", "D100"))
        const set = page.picksPart.together
        verify(set.folded.length > 0, JSON.stringify(set.notes))
        const kind = set.folded[0].kind
        const fold = find(page, "togetherFold_" + kind)
        compare(findChild(fold, "togetherNote"), null, "folded")
        find(fold, "togetherFoldButton").clicked()
        tryVerify(() => findChild(fold, "togetherNote") !== null)
        compare(find(fold, "togetherNote").text, set.notes.find(n => n.kind === kind).text)
        find(fold, "togetherFoldButton").clicked()
        tryVerify(() => findChild(fold, "togetherNote") === null, 1000, "closed again")
        verify(find(page, "togetherTotals").text.startsWith("2 plugins, "))
    }

    function test_theRowsFitAt384And320() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100"))
        verify(importFile(page, "more.json", "A plugin with a rather long name to wrap", "D101"))
        const part = find(page, "settingsTogether")
        for (const w of [384, 320]) {
            page.width = w
            tryVerify(() => part.width > 0 && part.width <= w)
            waitForPolish(part)
            compare(pastTheEdge(part, part, []), [], "at " + w)
            verify(!part.oneRow)
        }
    }

    function test_aButtonOnTheRowKeepsItsWholeWord() {
        const page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "D100"))
        const part = find(page, "settingsTogether")
        // A width with a fraction, as a scaled screen's font gives
        for (const name of ["togetherObd2Pick", "togetherUp", "togetherDown", "togetherUnpick"])
            find(page, name).leftPadding += 0.4
        for (const w of [1100, 700]) {
            page.width = w
            tryVerify(() => part.oneRow && part.width <= w)
            waitForPolish(part)
            for (const name of ["togetherObd2Pick", "togetherUp", "togetherDown", "togetherUnpick"]) {
                const b = find(page, name)
                verify(b.width >= b.implicitWidth && b.contentItem.lineCount === 1, name + " at " + w + ": " + b.width + " < " + b.implicitWidth)
            }
        }
    }

    // Said once: the Log line and the Signals page's line, until Dismiss
    function test_theCarryOverLineShowsOnceAndDismisses() {
        const kept = Bridge.keepSignalText(JSON.stringify({
            havne_signals: 1, name: "Boostie", source: { name: "t" }, extends: "obd2", ecus: [{ id: "pcm", rx: "7E8" }],
            signals: [{ key: "boost", name: "Boost", read: { service: "22", number: "D100" }, field: { byte: 0 } }]
        }), "", "", "")
        verify(kept.ok, kept.words)
        const profile = kept.profiles[0]
        let page = createPage()
        page.open("signals")
        press(page, "vehicleNew")
        const ahead = Bridge.vehicleSet(["obd2", profile], "", "Vehicle 1")
        compare(ahead.beside.length, 1, JSON.stringify(ahead.notes))
        const b = JSON.parse(JSON.stringify(ahead.beside[0]))
        page.saveVehicles(VehicleBook.change(page.vehicles, e => e.plotted = [b.baseTick]))
        const unit = Bridge.profileSignals("mock://?profile=obd2").find(r => r.ref === b.baseRef).unit
        const saved = Bridge.saveConditions(JSON.stringify({ havne_conditions: 1, conditions: [
            { key: "hi", name: "Boost high", when: { signal: [b.baseRef], unit: unit, above: 10 },
              alert: { level: "warning", banner: true } }] }))
        verify(saved.ok, saved.words)

        page.saveVehicles(VehicleBook.setPicks(page.vehicles, ["obd2", profile]))
        tryVerify(() => VehicleBook.stepDone(page.pickedVehicle, "beside-obd2"), 2000, "carried at the first merge")
        compare(page.pickedVehicle.plotted, [b.standingKey])
        compare(JSON.parse(Bridge.conditionsText()).conditions[0].when.signal, ["key:" + b.standingKey, b.baseRef])
        const line = "1 alert and 1 tick that showed Boostie's 'Boost' keep showing it; obd2's 'Boost' is read beside it"
        const carried = find(page, "togetherCarried")
        verify(carried.visible)
        compare(find(page, "togetherCarriedText").text, line)

        page.destroy()
        wait(10)
        page = createPage()
        page.open("signals")
        verify(find(page, "togetherCarried").visible, "kept until dismissed")
        find(page, "togetherCarriedDismiss").clicked()
        verify(!find(page, "togetherCarried").visible)
        verify(VehicleBook.stepDone(page.pickedVehicle, "beside-obd2-said"))
        page.destroy()
        wait(10)
        page = createPage()
        page.open("signals")
        verify(!find(page, "togetherCarried").visible, "said once")
        compare(page.pickedVehicle.plotted, [b.standingKey], "and carried once")
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[]}')
    }
}
