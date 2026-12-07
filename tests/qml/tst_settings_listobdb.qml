
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsListObdb"

    function newVehiclePage() {
        const page = createPage()
        press(page, "vehicleNew")
        return page
    }

    function test_aListsAddressTakesTheVehiclesSetOnlyWhereItIsAsked() {
        const page = createPage()
        page.j2534Devices = []
        page.serialPorts = [{ name: "COM5", device: "" }]
        page.bluetoothAdapters = []
        page.canInterfaces = [{ name: "vcan0", kind: "vcan", up: true },
                              { name: "can0", kind: "can", up: true, modes: ["one-shot"] },
                              { name: "can1", kind: "can", up: true, modes: ["listen-only"] },
                              { name: "can2", kind: "can", up: false, modes: ["one-shot"] }]
        press(page, "vehicleNew")
        compare(page.connectFromPart.listConnectUri("elm327://COM5"), "elm327://COM5", "obd2 alone is Default")
        compare(page.connectFromPart.listConnectUri("socketcan://vcan0"), "socketcan://vcan0?profile=obd2")
        verify(importFile(page, "plain.json", "Plain"))
        verify(importFile(page, "plus.json", "Plus", "D101", true))
        const plus = "plugin.plus.base"
        compare(page.picksPart.picks, ["obd2", "plugin.plain.base", plus])
        const set = page.picksPart.together.profile

        compare(page.connectFromPart.listConnectUri("elm327://COM5"), "elm327://COM5?profile=" + set)
        compare(page.connectFromPart.listConnectUri("j2534://Vendor X"), "j2534://Vendor X?profile=" + set)
        compare(page.connectFromPart.listConnectUri("elm327://192.168.0.10:35000?poll=0C"),
                "elm327://192.168.0.10:35000?poll=0C&profile=" + set,
                "appended last, the other keys where they were")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=obd2"), "elm327://COM5?profile=obd2",
                "an address that names a profile wins")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=raw&poll=0C"),
                "elm327://COM5?profile=raw&poll=0C")
        compare(page.connectFromPart.listConnectUri("mock://demo"), "mock://demo", "the demo's Default isn't obd2")
        compare(page.connectFromPart.listConnectUri("replay://C:/recordings/one"), "replay://C:/recordings/one")

        compare(page.connectFromPart.listConnectUri("socketcan://vcan0"), "socketcan://vcan0?profile=" + set,
                "a virtual bus sends")
        compare(page.connectFromPart.listConnectUri("socketcan://can0"), "socketcan://can0?profile=" + set,
                "a controller up in one-shot mode sends")
        compare(page.connectFromPart.listConnectUri("socketcan://can1"), "socketcan://can1", "a listener keeps listening")
        compare(page.connectFromPart.listConnectUri("socketcan://can2"), "socketcan://can2", "down")
        compare(page.connectFromPart.listConnectUri("socketcan://can9"), "socketcan://can9", "not listed")

        compare(page.connectFromPart.connectProfileWords["elm327://COM5"], "Vehicle 1")
        compare(page.connectFromPart.connectProfileWords["socketcan://vcan0"], "Vehicle 1")
        compare(page.connectFromPart.connectProfileWords["socketcan://can1"], undefined,
                "no word on a row that isn't composed")
        compare(page.connectFromPart.listProfileWord("elm327://COM5?profile=" + plus), "Plus",
                "a plugin's profile by its name")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=" + plus),
                "elm327://COM5?profile=" + plus, "a pick's profile, named, is read")
        compare(page.connectFromPart.listProfileWord("elm327://COM5?profile=raw"), "")
        compare(page.connectFromPart.listProfileWord("mock://demo"), "")

        page.saveVehicles(VehicleBook.setPicks(page.vehicles, ["obd2", "plugin.gone.base", plus]))
        compare(page.picksPart.together.reads, "refused")
        compare(page.connectFromPart.listConnectUri("elm327://COM5"), "elm327://COM5")
        verify(page.connectFromPart.setRefusal("elm327://COM5") !== "")
        compare(page.connectFromPart.listProfileWord("elm327://COM5?profile=plugin.gone.base"), "a plugin not in the store")

        page.saveVehicles(VehicleBook.setPicks(page.vehicles, ["obd2", plus]))
        const now = page.picksPart.together.profile
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=plugin.plain.base&poll=0C"),
                "elm327://COM5?poll=0C&profile=" + now, "the vehicle's set is read in its place")
        compare(page.connectFromPart.listProfileWord("elm327://COM5?profile=plugin.plain.base"), "Vehicle 1")
        compare(page.connectFromPart.listConnectUri("mock://demo?profile=plugin.plain.base"), "mock://demo")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=user.old"), "elm327://COM5?profile=" + now)
        press(page, "vehicle_none")
        compare(page.connectFromPart.listConnectUri("elm327://COM5"), "elm327://COM5", "no vehicle, no set")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=" + plus), "elm327://COM5",
                "nor a plugin's profile")
        compare(page.connectFromPart.listConnectUri("elm327://COM5?profile=raw"), "elm327://COM5?profile=raw")
        compare(page.connectFromPart.connectProfileWords["elm327://COM5"], undefined)
    }

    function endSession() {
        const closed = Harness.emulatorClients("closed")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        tryVerify(() => Harness.emulatorClients("closed") > closed, 5000,
                  "the emulator sees the host go")
    }

    function test_aListConnectOnAnAdapterReadsTheVehiclesSetAndKeepsTheRowsAddress() {
        const page = newVehiclePage()
        verify(importFile(page, "plus.json", "Plus", "1E1C", true))
        const uri = emulatorUri()
        const composed = uri + "?profile=" + page.picksPart.together.profile
        const field = find(page, "uriField")
        field.text = ""
        page.connectFromPart.connectFromList(uri)
        compare(field.text, composed)
        tryVerify(() => Bridge.connected, 10000, "connects")
        compare(Bridge.currentUri, composed)
        compare(find(page, "errorLabel").text, "")
        tryVerify(() => Bridge.signalModel.rowCount() > 0, 5000)
        verify(Bridge.profileSignals(Bridge.currentUri).some(r => r.ref === "key:a"),
               "the session reads the plugin's signal with obd2's")
        tryVerify(() => page.pickedVehicle.uri === uri, 10000, "the vehicle keeps the row's address")
        endSession()
        sameList(page.connectFromPart.connectUris, [uri])
        compare(page.connectFromPart.connectProfileWords[uri], "Vehicle 1", "the row says what it reads")

        press(page, "vehicleNew")
        compare(page.picksPart.picks, ["obd2"])
        compare(page.connectFromPart.connectProfileWords[uri], undefined)
        page.connectFromPart.connectFromList(uri)
        compare(field.text, uri)
        tryVerify(() => Bridge.connected, 10000, "connects")
        compare(Bridge.currentUri, uri, "not the first vehicle's plugin")
        tryVerify(() => page.pickedVehicle.uri === uri, 10000)
        endSession()

        press(page, "vehicle_" + page.vehicles.list[0].id)
        compare(field.text, composed)
    }

    function test_aRowNamingAPluginReadsItOnlyForAVehicleThatPicksIt() {
        const page = newVehiclePage()
        verify(importFile(page, "plus.json", "Plus", "1E1C", true))
        const uri = emulatorUri()
        const composed = uri + "?profile=plugin.plus.base"
        const field = find(page, "uriField")
        field.text = composed
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "connects")
        tryVerify(() => page.pickedVehicle.uri === composed, 10000, "kept as typed")
        sameList(page.connectFromPart.recentUris, [composed])
        endSession()
        compare(page.connectFromPart.listConnectUri(composed), composed, "its vehicle picks the plugin")
        compare(page.connectFromPart.connectProfileWords[composed], "Plus")

        press(page, "vehicleNew")
        compare(page.connectFromPart.listConnectUri(composed), uri)
        compare(page.connectFromPart.connectProfileWords[composed], undefined, "no word: it reads Default")
        page.connectFromPart.connectFromList(composed)
        compare(field.text, uri)
        tryVerify(() => Bridge.connected, 10000, "connects")
        compare(Bridge.currentUri, uri, "not the first vehicle's plugin")
        tryVerify(() => page.pickedVehicle.uri === uri, 10000, "nor is it remembered as this vehicle's")
        sameList(page.connectFromPart.recentUris, [uri, composed])
        compare(page.vehicles.list[0].uri, composed, "the first vehicle's stays")
        endSession()
    }

    function test_aKeptRowFollowsTheVehiclesPicks() {
        let page = createPage()
        press(page, "vehicleNew")
        verify(importFile(page, "plus.json", "Plus", "1E1C", true))
        verify(importFile(page, "more.json", "More", "D102", true))
        const uri = emulatorUri()
        const both = uri + "?profile=" + page.picksPart.together.profile
        find(page, "uriField").text = ""
        page.connectFromPart.connectFromList(uri)
        tryVerify(() => Bridge.connected, 10000, "connects")
        compare(Bridge.currentUri, both)
        tryVerify(() => page.pickedVehicle.uri === uri, 10000)
        endSession()

        page.open("signals")
        pressRow(page, "plugin.plus.base")
        compare(page.picksPart.picks, ["obd2", "plugin.more.base"])
        const more = uri + "?profile=" + page.picksPart.together.profile
        verify(more !== both)
        sameList(page.connectFromPart.connectUris, [uri])
        compare(page.connectFromPart.connectProfileWords[uri], "Vehicle 1")
        compare(page.connectFromPart.listConnectUri(uri + "?profile=plugin.plus.base"), more,
                "a row that names the pick undone reads the set of now")
        page.connectFromPart.connectFromList(uri)
        tryVerify(() => Bridge.connected, 10000, "connects")
        compare(Bridge.currentUri, more)
        endSession()

        page.destroy()
        wait(10)
        stored.sync()
        compare(stored.value("uri"), uri, "the last address is the row's")
        page = createPage()
        compare(find(page, "uriField").text, more, "and the field reads the set of now")

        verify(page.rowActionsPart.removePlugin(page.picksPart.pluginList.find(p => p.id === "more").sha256))
        compare(page.picksPart.picks, ["obd2"])
        compare(page.connectFromPart.listConnectUri(uri), uri)
        compare(page.connectFromPart.connectProfileWords[uri], undefined)
    }

    function test_anObdbSetShowsItsReportBeforeItIsKept() {
        const page = createPage()
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        page.open("signals")
        verify(!find(page, "obdbReport").visible)
        verify(obdbRead(page, ""))
        verify(find(page, "obdbReport").visible)
        compare(find(page, "obdbSummary").text,
                "Daily driver OBDb from OBDb: 6 signals converted, 5 fields differ, 6 left out, "
                + "no model year, so the commands OBDb gives for some years only are left out")
        find(page, "obdbYearField").text = "2021"
        compare(find(page, "obdbSummary").text,
                "Daily driver OBDb from OBDb: 7 signals converted, 6 fields differ, "
                + "5 left out, model year 2021")
        compare(find(page, "obdbChanged").count, 6)
        compare(find(page, "obdbSkipped").count, 5)
        compare(find(page, "obdbFileNotes").count, 2)
        compare(find(page, "obdbKeep").text, "Keep")
        compare(page.picksPart.pluginList.length, 0, "nothing kept yet")
        compare(Harness.storedPlugins(), [])

        press(page, "obdbKeep")
        verify(!find(page, "importPanel").visible)
        compare(page.picksPart.picks, ["obd2", "plugin.daily-driver-obdb.my2021"], "a typed year names the variant")
        compare(find(page, "signalNote").text, "Daily driver OBDb 1.0.0 added: picked for Daily driver")
        const row = rowOf(page, "plugin.daily-driver-obdb.my2021")
        compare(find(row, "rowCaption").text, "For this car:")
        compare(find(row, "rowTitle").text, "Daily driver OBDb 1.0.0")
        compare(find(row, "rowReads").text, "obd2 + 7 signals · yours")
        compare(Harness.storedPlugins().length, 1)
        verify(page.picksPart.pluginList[0].obdb)
    }

    function test_theObdbYearComesFromAVin() {
        const page = newVehiclePage()
        page.open("signals")
        compare(page.importPart.obdbVinYear(), 0)
        find(page, "vinLookupField").text = "1FAFAKE10M0000001"
        compare(page.importPart.obdbVinYear(), 2021)
        find(page, "vinLookupField").text = "not one"
        compare(page.importPart.obdbVinYear(), 0)
        find(page, "vinLookupField").text = ""

        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "connected")
        verify(!find(page, "signalImport").enabled, "nothing changes the store while it runs")
        Bridge.identifyForTesting("1FAFAKE13Y0000001")
        compare(page.importPart.obdbVinYear(), 0, "not the picked vehicle's VIN")
        const salt = page.vehicles.salt !== "" ? page.vehicles.salt : Bridge.newSalt()
        const doc = VehicleBook.copy(page.vehicles)
        doc.salt = salt
        page.saveVehicles(VehicleBook.change(doc, v => v.vinKey = Bridge.vinKey(salt)))
        Bridge.identifyForTesting("1FAFAKE13Y0000001")
        compare(page.importPart.obdbVinYear(), 2000)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
        compare(Bridge.vinModelYear(""), 0, "the VIN went with the session")
        compare(page.importPart.obdbVinYear(), 2000, "its year stays")
        verify(find(page, "signalImport").enabled)

        verify(obdbRead(page, "19x") === false)
        compare(find(page, "signalProblem").text, "A model year is 1980 to 2039, or empty for none")
        verify(!find(page, "obdbReport").visible)
        verify(find(page, "importPanel").visible, "the set waits for a year")
        find(page, "obdbYearField").text = "1979"
        compare(find(page, "signalProblem").text, "A model year is 1980 to 2039, or empty for none")
        find(page, "obdbYearField").text = "2021"
        compare(find(page, "signalProblem").text, "")
        verify(find(page, "obdbReport").visible)
        compare(page.importPart.obdbReport.year, 2021)

        verify(obdbRead(page, ""))
        compare(find(page, "obdbYearField").text, "2000", "the field takes the car's year")
        verify(page.importPart.obdbYearFromVin)
        compare(page.importPart.obdbReport.year, 2000)
        press(page, "obdbKeep")
        compare(page.picksPart.picks, ["obd2", "plugin.vehicle-1-obdb.base"], "a VIN's year names no variant")
    }

}
