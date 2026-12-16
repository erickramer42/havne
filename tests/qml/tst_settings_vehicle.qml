
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsVehicle"

    function ownText(page, i) {
        return find(find(page, "ownSignal_" + i), "ownSignalText").text
    }

    function test_theFormSavesTheVehiclesOwnSignals() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("ownform")
        verify(find(page, "signalForm").visible)
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(find(page, "formNote").text, "Trans Temp saved in Vehicle 1 signals")
        compare(ownText(page, 0), "Trans Temp: 22 1E1C on 7E8")
        const own = "plugin.vehicle-1-signals.base"
        compare(page.pickedVehicle.own, own, "the vehicle's own variant")
        compare(page.picksPart.picks, ["obd2", own], "made with the first save, and picked")
        compare(find(rowOf(page, own), "rowTitle").text, "Vehicle 1 signals 1.0.0")
        compare(find(rowOf(page, own), "rowReads").text, "1 signal · yours")
        compare(find(rowOf(page, own), "rowCaption").text, "For this car:")
        verify(findChild(page, "profile_" + page.picksPart.together.profile), "the vehicle's set under Profile")
        compare(Harness.storedPlugins().length, 1)

        page.ownPart.fillForm(SignalForm.emptyFields())
        typeSignal(page, "Gear", "D101")
        press(page, "formKind_enum")
        find(page, "formValues").text = "0=Park, 3=Drive"
        press(page, "formSave")
        compare(page.ownSignals.map(s => s.key), ["trans_temp", "gear"])
        compare(page.ownSignals[1].values, { "0": "Park", "3": "Drive" })
        compare(Harness.storedPlugins().length, 1, "one copy: the plugin's newest")
        compare(page.picksPart.pluginList.length, 1, "no second plugin")
        compare(page.pickedVehicle.own, own)
        compare(page.picksPart.picks, ["obd2", own])
        compare(find(rowOf(page, own), "rowReads").text, "2 signals · yours")

        press(page, "ownEdit_0")
        compare(find(page, "formName").text, "Trans Temp")
        compare(find(page, "formBits").text, "16")
        compare(page.ownPart.formKind, "number")
        find(page, "formNumber").text = "1E1D"
        press(page, "formSave")
        compare(page.ownSignals.map(s => s.read.number), ["1E1D", "D101"])

        const what = page.rowActionsPart.variantSave(rowData(page, own))
        compare(what.file, "vehicle-1-signals.json")
        const url = Harness.writeScratchFile("own.json", "")
        page.rowActionsPart.saving = what
        verify(page.rowActionsPart.saveTo(url))
        compare(JSON.parse(Harness.readScratchFile(url)).signals.map(s => s.name),
                ["Trans Temp", "Gear"])

        press(page, "ownRemove_1")
        compare(page.ownSignals.length, 1)
        compare(find(page, "formNote").text, "Removed from Vehicle 1 signals")
        press(page, "ownRemove_0")
        compare(page.ownSignals.length, 1, "asked first")
        const question = find(page, "ownConfirm")
        verify(question.visible, "asked under the own signals, where it was pressed")
        compare(find(question, "signalsConfirmText").text,
                "Remove Vehicle 1 signals? It is yours, and no other copy exists")
        find(question, "signalsConfirmRemove").clicked()
        compare(page.picksPart.picks, ["obd2"])
        compare(page.pickedVehicle.own, "")
        compare(Harness.storedPlugins(), [])

        typeSignal(page, "Oil Temp", "D103")
        press(page, "formSave")
        compare(find(page, "formProblem").text, "")
        compare(page.pickedVehicle.own, own)
        compare(page.picksPart.picks, ["obd2", own])
    }

    function test_theLastSignalsRemoveAsksWhereThePluginHasSeveralVariants() {
        const page = createPage()
        press(page, "vehicleNew")
        typeSignal(page, "Trans Temp", "1E1C", "16")
        press(page, "formSave")
        const own = page.pickedVehicle.own
        const url = Harness.writeScratchFile("second.json", signalFileText("Second", "D105"))
        verify(page.importPart.importFile(url))
        verify(page.importPart.keepPending(page.ownPlace.plugin.sha256, "second"))
        compare(page.ownPlace.plugin.variants.length, 2, "a second variant")
        press(page, "ownRemove_0")
        compare(page.pickedVehicle.own, own, "asked first, nothing removed")
        const question = find(page, "ownConfirm")
        verify(question.words !== "", "asked under the own signals")
        verify(find(question, "signalsConfirmText").text.startsWith("Remove the variant "),
               find(question, "signalsConfirmText").text)
        find(question, "signalsConfirmCancel").clicked()
        compare(page.pickedVehicle.own, own, "Cancel keeps it")
        press(page, "ownRemove_0")
        find(find(page, "ownConfirm"), "signalsConfirmRemove").clicked()
        compare(page.pickedVehicle.own, "", "the variant went once asked")
        compare(Harness.storedPlugins().length, 1, "the plugin stayed with its other variant")
    }

    function test_aMockSessionLeavesTheVehicleAloneAndLocksTheSection() {
        const page = createPage()
        press(page, "vehicleNew")
        const kept = "elm327://COM6?profile=uds-generic&did=F190"
        page.saveVehicles(VehicleBook.rememberUri(page.vehicles, kept))
        press(page, "vehicle_none")
        find(page, "uriField").text = "mock://demo"
        tap(find(page, "vehicle_v1"))
        compare(find(page, "uriField").text, kept, "picking a vehicle fills its connection")
        verify(find(page, "profile_uds-generic").checked, "read back into the row")
        compare(find(page, "didField").text, "F190")
        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "the mock connects")
        verify(!find(page, "vehicleNew").enabled)
        verify(!find(page, "vehicle_none").enabled)
        verify(!find(page, "vehicleForgetAll").enabled)
        Bridge.signalModel.toggleSubscribed(0)
        compare(page.pickedVehicle.uri, kept, "a mock's URI isn't kept")
        compare(page.pickedVehicle.unplotted, [], "nor its plotting")
        Bridge.signalModel.toggleSubscribed(0)
    }

    function test_anAdaptersConnectKeepsItsVehiclesSetup() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        let log = []
        const collect = line => log.push(line)
        Bridge.logMessage.connect(collect)
        const page = createPage()
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        const uri = "j2534://" + Harness.fakeDllPath
        find(page, "uriField").text = uri
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "the fake connects")
        compare(page.pickedVehicle.uri, uri)
        tryVerify(() => page.pickedVehicle.vinKey !== "", 5000, "the VIN is learned")
        verify(page.vehicles.salt.length === 32, "a salt made for it")
        verify(log.includes("Vehicle: Daily driver (recognized from now on)"), log.join("\n"))
        verify(!JSON.stringify(page.vehicles).includes("ZZZFAKE11M0000001"), "no VIN in the store")

        Bridge.signalModel.toggleSubscribed(1)   // Coolant Temp: plotted by rank
        const unticked = Bridge.signalModel.unplottedKeys()
        compare(unticked, ["7E8:4105:2.0:8"], "by its key")
        compare(page.pickedVehicle.unplotted, unticked, "an untick is kept")
        Bridge.signalModel.toggleSubscribed(5)   // Throttle Position: unranked
        compare(Bridge.signalModel.plottedKeys(), ["7E8:4111:2.0:8"])
        compare(page.pickedVehicle.plotted, ["7E8:4111:2.0:8"], "a tick past the default too")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        log = []
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "connects again")
        compare(Bridge.signalModel.unplottedKeys(), unticked, "the untick comes back")
        compare(Bridge.signalModel.plottedKeys(), ["7E8:4111:2.0:8"], "and the tick")
        tryVerify(() => log.includes("Vehicle: Daily driver"), 5000, "recognized: " + log.join("\n"))
        Bridge.logMessage.disconnect(collect)
    }

    function test_ticksKeptByNameAreReadAndRewrittenByKey() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const page = createPage()
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        const elsewhere = "7E9:62F410:3.0:16"   // another plugin's signal
        page.saveVehicles(VehicleBook.rememberPlotting(page.vehicles,
            ["Throttle Position", elsewhere], ["Coolant Temp"]))
        find(page, "uriField").text = "j2534://" + Harness.fakeDllPath
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "the fake connects")
        tryVerify(() => page.plottedApplied, 5000, "the vehicle's choices applied")
        compare(Bridge.signalModel.unplottedKeys(), ["7E8:4105:2.0:8"], "the name's row is unticked")
        compare(Bridge.signalModel.plottedKeys(), ["7E8:4111:2.0:8", elsewhere],
                "the name's row ticked, the other carried")
        compare(page.pickedVehicle.plotted, ["Throttle Position", elsewhere],
                "the book is as it was until a tick")

        Bridge.signalModel.toggleSubscribed(2)   // RPM: plotted by rank
        compare(page.pickedVehicle.unplotted, ["7E8:4105:2.0:8", "7E8:410C:2.0:16"],
                "written by key")
        compare(page.pickedVehicle.plotted, ["7E8:4111:2.0:8", elsewhere],
                "and the tick no row answers is still the vehicle's")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "connects again")
        tryVerify(() => page.plottedApplied, 5000, "the vehicle's choices applied")
        compare(Bridge.signalModel.unplottedKeys(), ["7E8:4105:2.0:8", "7E8:410C:2.0:16"])
        compare(Bridge.signalModel.plottedKeys(), ["7E8:4111:2.0:8", elsewhere])
    }

    function test_theCarsVinNamingAnotherVehicleOffersItAndPicksNothing() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        let log = []
        const collect = line => log.push(line)
        Bridge.logMessage.connect(collect)
        const page = createPage()
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        const daily = page.pickedVehicle.id
        const uri = "j2534://" + Harness.fakeDllPath
        find(page, "uriField").text = uri
        press(page, "connectButton")
        tryVerify(() => page.pickedVehicle.vinKey !== "", 10000, "the VIN is learned")
        const note = find(page, "vehicleVinPickNote")
        verify(!note.visible, "learning the VIN is no offer")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)

        find(page, "vehicleLabelField").text = "Weekend car"
        press(page, "vehicleNew")
        const weekend = page.pickedVehicle.id
        find(page, "uriField").text = uri
        log = []
        press(page, "connectButton")
        const offer = "Vehicle: Weekend car (the car's VIN is Daily driver's; pick Daily driver for the next connect)"
        tryVerify(() => log.includes(offer), 10000, "the offer is logged")
        verify(!log.some(l => l.startsWith("Vehicle: Daily driver")), "no line names it as the one read")
        compare(page.pickedVehicle.id, weekend, "the session's pick stays")
        page.open("vehicle")
        verify(note.visible)
        const said = "This car's VIN is Daily driver's and Weekend car is picked. "
                     + "Pick Daily driver to read its signals at the next connect"
        compare(note.text, said)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        verify(note.visible, "it stays true after the session")
        compare(note.text, said)
        compare(page.pickedVehicle.id, weekend)

        const own = page.ownPart
        find(page, "vehicleLabelField").text = "Third car"
        press(page, "vehicleNew")
        compare(own.vinPickNote, "", "New ends the offer")
        press(page, "vehicle_" + weekend)
        press(page, "connectButton")
        tryVerify(() => own.vinPickNote !== "", 10000, "offered again by the next session")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        press(page, "connectButton")
        compare(own.vinPickNote, "", "a session's start ends it")
        tryVerify(() => own.vinPickNote !== "", 10000, "and the VIN offers it again")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        press(page, "vehicle_" + daily)
        compare(own.vinPickNote, "", "the user's pick ends it")
        Bridge.logMessage.disconnect(collect)
    }

    function test_theVinsNamingAnotherVehicleLeavesTheFieldAndTheConnection() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const log = []
        const collect = line => log.push(line)
        Bridge.logMessage.connect(collect)
        const page = createPage()
        const uri = "j2534://" + Harness.fakeDllPath
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        find(page, "uriField").text = uri
        press(page, "connectButton")
        tryVerify(() => page.pickedVehicle.vinKey !== "", 10000, "the VIN is learned")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)

        find(page, "vehicleLabelField").text = "Weekend car"
        press(page, "vehicleNew")
        const weekend = page.pickedVehicle.id
        verify(importFile(page, "extras.json", "Extras"))
        find(page, "uriField").text = uri
        page.uriPart.chooseProfile("plugin.extras.base")
        const named = uri + "?profile=plugin.extras.base"
        compare(find(page, "uriField").text, named)
        press(page, "connectButton")
        tryVerify(() => Bridge.connected && page.pickedVehicle.uri === named, 30000,
                  "the connect keeps the URI")
        tryVerify(() => log.some(l => l.includes("the car's VIN is Daily driver's")), 10000,
                  "the VIN has been read")
        compare(page.pickedVehicle.id, weekend, "the pick stays")
        compare(find(page, "uriField").text, named, "the field stays")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        compare(page.pickedVehicle.id, weekend)
        compare(find(page, "uriField").text, named, "the field keeps the plugin after the session")
        compare(page.pickedVehicle.uri, named, "the vehicle keeps its own plugin's connection")
        Bridge.logMessage.disconnect(collect)
    }

}
