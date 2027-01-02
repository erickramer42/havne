
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsDevices"

    function test_aTypedUriSetsTheRow() {
        const page = createPage()
        const uri = find(page, "uriField")
        const did = find(page, "didField")
        const didRow = find(page, "didRow")
        const hint = find(page, "profileHint")

        type(uri, "mock://demo?profile=uds-generic&did=1E1C:u16")
        compare(uri.text, "mock://demo?profile=uds-generic&did=1E1C:u16", "left as typed")
        compare(page.uriPart.profileChoice, "uds-generic")
        verify(find(page, "profile_uds-generic").checked)
        verify(!find(page, "profile_default").checked)
        verify(didRow.visible)
        compare(did.text, "1E1C:u16")
        verify(hint.text.indexOf("Service 0x22") >= 0, "the hint is uds-generic's: " + hint.text)

        press(page, "profile_default")
        compare(uri.text, "mock://demo")
        press(page, "profile_uds-generic")
        compare(uri.text, "mock://demo?profile=uds-generic&did=1E1C:u16", "the DIDs are back")

        type(uri, "j2534://Vendor?profile=raw&filter=0x7E9")
        compare(page.uriPart.profileChoice, "raw")
        verify(find(page, "profile_raw").checked)
        verify(!didRow.visible)
        compare(uri.text, "j2534://Vendor?profile=raw&filter=0x7E9", "left as typed")
        press(page, "profile_default")
        compare(uri.text, "j2534://Vendor?filter=0x7E9", "a typed filter stays")

        type(uri, "j2534://Vendor?profile=obd2")
        compare(page.uriPart.profileChoice, "obd2")
        verify(!find(page, "profile_default").checked)
        verify(!find(page, "profile_raw").checked)
        verify(hint.text.indexOf("obd2") >= 0, "the hint names it: " + hint.text)
        type(uri, "j2534://Vendor")
        compare(page.uriPart.profileChoice, "default")
        verify(find(page, "profile_default").checked)
    }

    function test_composedUdsGenericUriConnectsThroughTheMock() {
        const page = createPage()
        const error = find(page, "errorLabel")
        press(page, "preset_mock")
        press(page, "profile_uds-generic")
        find(page, "didField").text = "1E1C:u16"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "the composed URI connects")
        compare(Bridge.currentUri, "mock://demo?profile=uds-generic&did=1E1C:u16")
        verify(!error.visible, "no error line: " + error.text)
        compare(Bridge.signalModel.rowCount(), 1, "one def per DID")
        verify(!find(page, "didField").enabled, "the choices are fixed while connected")
        verify(!find(page, "profile_raw").enabled)
        verify(!find(page, "preset_mock").enabled)
        compare(find(page, "connectButton").text, "Disconnect")
    }

    function test_theKeepAwakeSwitchComesBack() {
        let page = createPage()
        Bridge.recording = true
        verify(find(page, "recordBox").checked)
        let box = find(page, "keepAwakeBox")
        verify(Bridge.keepAwake, "on by default")
        verify(box.checked)
        compare(box.text, "Keep the computer awake while connected")
        compare(find(page, "keepAwakeNote").text,
                "For an adapter. A closed lid still sleeps it.")
        box.toggle()
        box.toggled()
        verify(!Bridge.keepAwake, "the bridge follows the switch")

        page.destroy()
        wait(10)
        Bridge.keepAwake = true   // a fresh bridge starts with it on
        Bridge.recording = false   // a fresh bridge starts with it off

        page = createPage()
        verify(Bridge.recording, "the Record switch comes back")
        verify(find(page, "recordBox").checked)
        verify(!Bridge.keepAwake, "the switch comes back off")
        verify(!find(page, "keepAwakeBox").checked)
        Bridge.keepAwake = true
        verify(find(page, "keepAwakeBox").checked, "bound to the bridge")
    }

    function connectAndLeave(page, uri) {
        const closed = Harness.emulatorClients("closed")
        find(page, "uriField").text = uri
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, uri + " connects")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        tryVerify(() => Harness.emulatorClients("closed") > closed, 5000,
                  "the emulator sees the host go")
    }

    function test_onlyASuccessfulConnectWritesTheRecentUris() {
        const emu = emulatorUri()
        const raw = emu + "?profile=raw"
        let page = createPage()
        sameList(page.connectFromPart.recentUris, [], "nothing yet")
        for (const uri of [emu, raw, emu])
            connectAndLeave(page, uri)
        sameList(page.connectFromPart.recentUris, [emu, raw], "newest first, once")

        find(page, "uriField").text = emu + "?profile=uds-generic"
        press(page, "connectButton")
        tryVerify(() => find(page, "errorLabel").visible, 5000, "core refuses it: no ?did=")
        sameList(page.connectFromPart.recentUris, [emu, raw], "a refusal writes nothing")

        page.destroy()
        wait(10)
        page = createPage()
        sameList(page.connectFromPart.recentUris, [emu, raw], "kept between runs")
    }

    function test_aReplayOrTheMockIsNeverKept() {
        const kept = "elm327://COM1?profile=obd2"
        const replay = "replay://" + Harness.replayFixtures + "/2026-10-25-engine-start?speed=max"
        stored.setValue("uri", replay)
        stored.setValue("recentUris", JSON.stringify([replay, kept, " MOCK://demo"]))
        stored.sync()
        let page = createPage()
        compare(find(page, "uriField").text, "", "the stored replay isn't the field's")
        sameList(page.connectFromPart.recentUris, [kept], "nor in the list")
        sameList(page.connectFromPart.parseRecentUris("[]", "mock://demo"), [], "the mock seeds nothing")
        verify(page.connectFromPart.keptUri("socketcan://can0") && page.connectFromPart.keptUri("j2534://Vendor"), "an adapter is kept")
        verify(!page.connectFromPart.keptUri("j2534://C:/t/Fake_J2534_legacy.dll")
               && !page.connectFromPart.keptUri("j2534://C:/t/fake_j2534.dll?profile=raw"), "a test rig is not kept")
        verify(page.connectFromPart.keptUri("fake://x") && page.connectFromPart.keptUri("j2534://Fake"), "only the fake DLL's file name marks a test rig")
        verify(page.connectFromPart.keptUri("j2534://C:/Fakeware/vendor.dll?profile=obd2"), "a directory named fake is a real adapter")
        verify(page.connectFromPart.profileMissingNote("j2534://Vendor") !== "", "no vehicle: the note says why")
        compare(page.connectFromPart.profileMissingNote("j2534://Vendor?profile=obd2"), "", "a named profile needs none")

        const field = find(page, "uriField")
        for (const uri of ["mock://demo", replay]) {
            field.text = uri
            press(page, "connectButton")
            tryVerify(() => Bridge.connected, 10000, uri + " connects")
            Bridge.disconnectSession()
            tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        }
        sameList(page.connectFromPart.recentUris, [kept], "a connect to either writes nothing")

        page.destroy()
        wait(10)
        stored.sync()
        compare(stored.value("uri"), "", "the stored replay is gone")
        compare(stored.value("recentUris"), JSON.stringify([kept]), "and the list without either")
    }

    function versionsOf(page, index) {
        const list = find(page, "deviceList")
        tryVerify(() => list.itemAtIndex(index) !== null, 2000, "the row has a delegate")
        const label = find(list.itemAtIndex(index), "deviceVersions")
        return label.visible ? label.text : ""
    }

    function listDevices(page, vendorName) {
        page.j2534Devices = [{ vendorName: vendorName, dllPath: "C:/drivers/fake.dll",
                               architecture: "x64" }]
        page.serialPorts = [{ name: "COM5", device: "" }]
    }

    function test_aDeviceShowsTheVersionsLastSeenThere() {
        let page = createPage()
        listDevices(page, "Fake")
        compare(versionsOf(page, 0), "", "nothing seen yet")
        compare(versionsOf(page, 1), "")

        page.rememberVersions("elm327://COM5?profile=raw", "ELM327 v1.4b, STN2255 v5.12.2")
        page.rememberVersions("mock://demo", "")
        compare(versionsOf(page, 1), "last seen: ELM327 v1.4b, STN2255 v5.12.2",
                "keyed by the URI's base, its query left out")
        page.rememberVersions("elm327://COM5", "ELM327 V2.1")
        compare(versionsOf(page, 1), "last seen: ELM327 V2.1", "another adapter on the port")
        compare(versionsOf(page, 0), "")

        page.destroy()
        wait(10)
        page = createPage()
        listDevices(page, "Fake")
        compare(versionsOf(page, 1), "last seen: ELM327 V2.1", "kept across a restart")
    }

    function test_twoDllsOfOneVendorGetOwnAddressesAndOwnHighlight() {
        const page = createPage()
        const uri = find(page, "uriField")
        const list = find(page, "deviceList")
        page.j2534Devices = [
            { vendorName: "Dual", dllPath: "C:/drivers/dual32.dll", architecture: "x86" },
            { vendorName: "dual", dllPath: "C:/drivers/dual64.dll", architecture: "x64" },
            { vendorName: "Solo", dllPath: "C:/drivers/solo.dll", architecture: "x64" }]
        page.serialPorts = []
        compare(page.devices[0].base, "j2534://C:/drivers/dual32.dll")
        compare(page.devices[1].base, "j2534://C:/drivers/dual64.dll")
        compare(page.devices[2].base, "j2534://Solo", "a lone vendor keeps its name")
        tryVerify(() => list.itemAtIndex(2) !== null, 2000, "the rows have delegates")

        tap(find(list.itemAtIndex(1), "deviceRowArea"))
        compare(uri.text, "j2534://C:/drivers/dual64.dll")
        verify(!page.isChosen(page.devices[0].base), "the x86 row is not chosen")
        verify(page.isChosen(page.devices[1].base))
        compare(list.itemAtIndex(0).border.width, 0)
        compare(list.itemAtIndex(1).border.width, 2)

        type(uri, "j2534://DUAL")
        verify(!page.isChosen(page.devices[0].base), "a saved vendor-name address picks core's x64 row")
        verify(page.isChosen(page.devices[1].base))

        page.rememberVersions("j2534://DUAL", "VX 1.2")
        compare(versionsOf(page, 1), "last seen: VX 1.2", "keyed to the row core opens")
        compare(versionsOf(page, 0), "")
        page.seenVersions = ({ "j2534://dual": "VX 0.9" })
        page.j2534Devices = page.j2534Devices.slice()
        compare(versionsOf(page, 1), "last seen: VX 0.9", "an earlier vendor-keyed note carries over")
        compare(versionsOf(page, 0), "")
    }

    function test_aDviRecentMatchesItsPairedDeviceAndKeepsItsOwnAddress() {
        const page = createPage()
        const uri = find(page, "uriField")
        const list = find(page, "deviceList")
        page.j2534Devices = []
        page.serialPorts = []
        page.canInterfaces = []
        page.bluetoothAdapters = [
            { name: "OBDX Pro", address: "00:11:22:33:44:55", kind: "bt" },
            { name: "Other adapter", address: "AA:BB:CC:DD:EE:FF", kind: "bt" }]
        page.connectFromPart.recentUris = ["dvi://bt:00:11:22:33:44:55?baud=500000"]
        compare(page.deviceRowsFirst.map(d => d.title), ["OBDX Pro"], "one row, by its name")
        compare(page.deviceRowsFolded.map(d => d.title), ["Other adapter"], "the rest fold")
        tryVerify(() => list.itemAtIndex(0) !== null, 2000, "the row has a delegate")

        tap(find(list.itemAtIndex(0), "deviceRowArea"))
        compare(uri.text, "dvi://bt:00:11:22:33:44:55", "the recent's own address, no query")
        verify(page.isChosen(page.devices[0].base), "chosen by link and address")
        verify(!page.isChosen(page.devices[1].base))

        const relay = find(page, "relayButton")
        verify(relay.enabled, "Relay takes the dvi://bt: address the row filled")
        type(uri, "dvi://ble:00:11:22:33:44:55")
        verify(!relay.enabled, "not for dvi://ble:")
        type(uri, "serial://COM3")
        verify(!relay.enabled, "not for a serial address")
        type(uri, "dvi://bt:00:11:22:33:44:55")

        page.vehicles = VehicleBook.rememberUri(VehicleBook.add(VehicleBook.empty(), "Other car"),
                                                "elm327://COM9")
        compare(page.ownPart.readOnceAdapter(), "dvi://bt:00:11:22:33:44:55",
                "Read once asks the typed dvi:// address, not the picked vehicle's adapter")
        type(uri, "serial://COM3")
        compare(page.ownPart.readOnceAdapter(), "elm327://COM9", "no typed adapter: the vehicle's")
        type(uri, "dvi://bt:00:11:22:33:44:55")

        page.connectFromPart.recentUris = []
        type(uri, "elm327://bt:00:11:22:33:44:55")
        compare(page.deviceAddress(page.devices[0]), "elm327://bt:00:11:22:33:44:55",
                "no recent: the paired address, never a guessed DVI")

        page.rememberVersions("dvi://bt:00:11:22:33:44:55?baud=500000", "OBDX 1.0")
        compare(versionsOf(page, 0), "last seen: OBDX 1.0", "versions seen over DVI show on the paired row")
        page.seenVersions = ({ "elm327://bt:00:11:22:33:44:55": "ELM 2.1" })
        page.bluetoothAdapters = page.bluetoothAdapters.slice()
        compare(versionsOf(page, 0), "last seen: ELM 2.1", "an earlier elm327:// note carries over")
    }

    function labels(page) {
        return page.vehicles.list.map(v => v.label)
    }

    function test_theVehicleSectionMakesNamesAndForgetsVehicles() {
        let page = createPage()
        page.open("vehicle")
        const field = find(page, "vehicleLabelField")
        verify(find(page, "vehicle_none").checked, "no vehicle to start")
        verify(!find(page, "vehicleDuplicate").enabled, "nothing to copy")
        compare(find(page, "vehicleLabelHint").text, "Left empty, New makes “Vehicle 1”")

        press(page, "vehicleNew")
        compare(labels(page), ["Vehicle 1"], "the default, with the field empty")
        compare(Bridge.vehicleLabel, "Vehicle 1", "the recording's label follows the pick")
        verify(find(page, "vehicle_v1").checked)

        field.text = "Daily driver"
        press(page, "vehicleRename")
        compare(labels(page), ["Daily driver"])
        compare(field.text, "", "the field empties for the next label")

        press(page, "vehicleDuplicate")
        compare(labels(page), ["Daily driver", "Daily driver (copy)"])
        compare(page.vehicles.picked, "v2")
        compare(find(page, "vehicleLabelHint").text,
                "Left empty, New makes “Vehicle 1” and Duplicate “Daily driver (copy 2)”")

        field.text = " daily DRIVER "
        verify(!find(page, "vehicleNew").enabled, "a label in use")
        verify(!find(page, "vehicleRename").enabled)
        page.open("vehicle")
        verify(find(page, "vehicleLabelProblem").visible)
        field.text = "x".repeat(41)
        verify(!find(page, "vehicleNew").enabled, "over 40 characters")
        field.text = ""

        press(page, "vehicleForget")
        compare(find(page, "vehicleConfirmText").text, "Forget Daily driver (copy)?")
        press(page, "vehicleCancel")
        compare(labels(page).length, 2, "Cancel keeps it")
        press(page, "vehicleForget")
        const v1 = find(page, "vehicle_v1")
        tryVerify(() => v1.x > 0, 2000, "the button is placed")
        tap(v1)
        compare(page.confirming, "", "picking another backs out")
        compare(labels(page).length, 2)
        press(page, "vehicleForget")
        press(page, "vehicleConfirm")
        compare(labels(page), ["Daily driver (copy)"])
        verify(find(page, "vehicle_none").checked)

        page.destroy()
        wait(10)
        page = createPage()
        compare(labels(page), ["Daily driver (copy)"])

        press(page, "vehicleForgetAll")
        compare(find(page, "vehicleConfirmText").text, "Forget all vehicles?")
        press(page, "vehicleConfirm")
        compare(page.vehicles, VehicleBook.empty())
    }

    function test_theDriveViewsSettingsRoundTrip_data() {
        return [{ tag: "4 s", ms: 4000 }, { tag: "Never", ms: 0 }]
    }

    function test_theDriveViewsSettingsRoundTrip(data) {
        const page = createPage()
        page.open("display")
        const display = find(page, "driveHideRow").parent
        display.driveShown = true
        display.orientationShown = true
        waitForRendering(page)
        mouseClick(find(page, "choice_driveHide_" + (data.ms === 4000 ? 2000 : 4000)))
        const seg = find(page, "choice_driveHide_" + data.ms)
        mouseClick(seg)
        verify(seg.selected, "the chosen segment shows it")
        for (const other of [2000, 4000, 8000, 0]) {
            if (other !== data.ms)
                verify(!find(page, "choice_driveHide_" + other).selected, "only one")
        }
        compare(find(page, "driveSettings").driveHideMs, data.ms)
        for (const mode of ["side", "follow", "upright"]) {
            const button = find(page, "choice_driveOrientation_" + mode)
            mouseClick(button)
            compare(find(page, "driveSettings").driveOrientation, mode)
            verify(button.selected, mode + " shows it")
        }
        tryVerify(() => { uiStore.sync(); return uiStore.value("driveHideMs", -1) === data.ms }, 3000, "written where it's read")
        tryVerify(() => { uiStore.sync(); return uiStore.value("driveOrientation", "") === "upright" }, 3000, "and the orientation")
    }

    function test_anAdaptersAddressListsTheVehiclesSet() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        page.connectPart.uriField.text = "elm327://COM3"
        compare(page.uriPart.offlineUri, "elm327://COM3", "obd2 alone is Default there")
        verify(importFile(page, "standin.json", "Standin"))
        page.connectPart.uriField.text = "elm327://COM3"
        compare(page.uriPart.profileChoice, "default")
        compare(page.uriPart.offlineUri, "mock://?profile=" + page.picksPart.together.profile)

        verify(importExample(page))
        pressRow(page, "plugin.example-sim.my2019")
        page.connectPart.uriField.text = "elm327://COM3"
        const set = page.picksPart.together.profile
        compare(page.uriPart.offlineUri, "mock://?profile=" + set)
        verify(Bridge.profileSignals(page.uriPart.offlineUri).some(r => r.ref === "key:clutch_slip"),
               "the plugin's own signals are listed")
        page.connectPart.uriField.text = "j2534://Some Adapter"
        compare(page.uriPart.offlineUri, "mock://?profile=" + set, "on any adapter")
        page.connectPart.uriField.text = "mock://demo"
        compare(page.uriPart.offlineUri, "mock://demo", "not on the demo, whose Default isn't obd2")

        page.connectPart.uriField.text = "elm327://COM3?profile=raw"
        compare(page.uriPart.offlineUri, "elm327://COM3?profile=raw", "a typed profile= wins")
        page.connectPart.uriField.text = "elm327://COM3"
        page.uriPart.chooseProfile("uds-generic")
        compare(page.uriPart.offlineUri, page.connectPart.uriField.text, "the Profile row's choice wins")
        verify(page.uriPart.offlineUri.indexOf("profile=uds-generic") >= 0, page.uriPart.offlineUri)

        page.uriPart.chooseProfile("default")
        compare(page.connectPart.uriField.text, "elm327://COM3")
        verify(page.rowActionsPart.removePlugin(page.picksPart.pluginList.find(p => p.id === "example-sim").sha256))
        compare(page.picksPart.picks, ["obd2", "plugin.standin.base"], "the pick goes with the plugin")
        page.connectPart.uriField.text = ""
        compare(page.uriPart.offlineUri, "mock://?profile=" + page.picksPart.together.profile,
                "the vehicle's set, with no address")
    }
}
