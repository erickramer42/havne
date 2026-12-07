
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

    function test_diagnoseOffCrossesToTheMock() {
        const page = createPage()
        const uri = find(page, "uriField")
        type(uri, "j2534://V?identify=0&diagnose=0")
        press(page, "preset_mock")
        compare(uri.text, "mock://demo?diagnose=0")

        const did = find(page, "didField")
        type(uri, "j2534://V?identify=0&profile=uds-generic&did=1E1C")
        compare(did.text, "1E1C")
        did.text = "1E1C, F190:text"
        compare(uri.text, "j2534://V?identify=0&profile=uds-generic&did=1E1C,F190:text")
        did.text = ""
        compare(uri.text, "j2534://V?identify=0&profile=uds-generic", "no DIDs, no did= key")
        press(page, "preset_mock")
        compare(uri.text, "mock://demo?profile=uds-generic",
                "a new scheme keeps the keys it takes: the mock takes no identify=")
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
        verify(page.connectFromPart.keptUri("socketcan://can0") && page.connectFromPart.keptUri("j2534://Fake"), "an adapter is kept")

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

    function test_aConnectFromTheListFillsTheFieldFirst() {
        const page = createPage()
        const field = find(page, "uriField")
        field.text = "mock://other"
        page.connectFromPart.connectFromList("mock://demo")
        compare(field.text, "mock://demo", "before the connect answers")
        verify(Bridge.connecting)
        tryVerify(() => Bridge.connected, 5000, "connects")
        compare(Bridge.currentUri, "mock://demo")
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
        return [{ tag: "2 s", ms: 2000 }, { tag: "4 s", ms: 4000 },
                { tag: "8 s", ms: 8000 }, { tag: "Never", ms: 0 }]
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

    function test_theOfflineUriFollowsTheFieldAndTheChoice() {
        const page = createPage()
        page.connectPart.uriField.text = ""
        compare(page.uriPart.offlineUri, "", "nothing typed, nothing chosen")

        page.uriPart.chooseProfile("obd2")
        compare(page.connectPart.uriField.text, "", "no URI is made up in the field")
        compare(page.uriPart.offlineUri, "mock://?profile=obd2")
        verify(Bridge.profileSignals(page.uriPart.offlineUri).some(r => r.ref === Bridge.gaugeSignals["speed"][1]),
               "a built-in profile's rows, with no URI typed")

        page.connectPart.uriField.text = "mock://demo"
        compare(page.uriPart.offlineUri, "mock://demo", "a typed URI is read as it is")
        page.uriPart.chooseProfile("obd2")
        compare(page.uriPart.offlineUri, "mock://demo?profile=obd2", "with the choice it composes")

        page.connectPart.uriField.text = ""
        press(page, "vehicleNew")
        page.open("signals")
        verify(importFile(page, "offline.json", "Offline"))
        page.uriPart.chooseProfile("plugin.offline.base")
        compare(page.uriPart.offlineUri, "mock://?profile=plugin.offline.base")
        compare(Bridge.profileSignals(page.uriPart.offlineUri).map(r => r.name), ["A"],
                "the picked vehicle's own plugin, before any connect")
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
