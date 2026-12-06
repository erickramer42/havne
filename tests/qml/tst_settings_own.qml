
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsOwn"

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

        compare(Bridge.profileSignals("mock://?profile=" + page.pickedVehicle.own).map(r => r.ref)
                    .filter(r => r.startsWith("key:")).sort(),
                ["key:boost_psi", "key:boost_psi_2", "key:trans_temp", "key:trans_temp_2"])

        press(page, "ownEdit_0")
        find(page, "formName").text = "Boost psi"
        press(page, "formSave")
        compare(find(page, "formProblem").text, "Boost psi is saved already: give this one another name")
        compare(page.ownSignals.map(s => s.name),
                ["Trans Fluid Temp", "Trans Temp", "Boost (psi)", "Boost psi"])
    }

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
