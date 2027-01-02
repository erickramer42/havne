
import QtCore
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneConnect"


    function test_theListsSayTheSetAConnectReads() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        verify(settings.importPart.importFile(Harness.writeExamplePlugin("list-words.havne-plugin.json")))
        try {
            settings.vehicles = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Desk car"),
                                                     ["plugin.example-sim.my2019"])
            const address = "elm327://bt:00:11:22:33:44:55"
            const list = dashConnectListOn(main, [], [
                { name: "OBD adapter", address: "00:11:22:33:44:55", kind: "bt" }])
            tryVerify(() => findChild(list, "connectRow_1") !== null, 2000, "the adapter and the demo")
            const word = "Desk car"
            const row = find(list, "connectRow_0")
            compare(find(row, "connectRowAddress").text, "OBD adapter")
            const kind = find(row, "connectRowKind")
            compare(kind.text, word, "in the kind's place on a phone")
            verify(kind.mapToItem(row, kind.width, 0).x <= row.width + 0.5, "inside its row")
            compare(row.Accessible.name, "OBD adapter, Bluetooth, " + word)
            compare(find(find(list, "connectRow_1"), "connectRowKind").text, "Demo data",
                    "the demo reads no plugin")
            compare(find(main.contentItem, "homePage").profileWords[address], word, "Home's list too")

            const dash = find(main.contentItem, "dashboardPage")
            const pages = find(dash, "dashPages")
            const bottom = onGlass(pages, main).y + pages.height
            dash.setupOffer = true
            const offer = find(dash, "dashSetupOffer")
            tryVerify(() => offer.visible, 2000, "the setup offer shows over the connect list's Dash")
            verify(waitForPolish(main), "laid out")
            compare(onGlass(pages, main).y + pages.height, bottom - offer.height - 8, "the pages make room")
            verify(onGlass(offer, main).y >= onGlass(pages, main).y + pages.height, "the offer is below the connect controls")
            verify(onGlass(offer, main).y + offer.height <= main.contentItem.height + 0.5, "and on the glass")
            for (const w of [384, 360, 320]) {
                main.width = w
                verify(waitForPolish(main), "laid out at " + w)
                const box = onGlass(offer, main)
                const words = onGlass(find(offer, "dashSetupOfferText"), main)
                verify(words.width >= 200, "the text keeps its room at " + w + ": " + words.width)
                for (const name of ["dashSetupOfferNo", "dashSetupOfferYes"]) {
                    const b = onGlass(find(offer, name), main)
                    verify(b.x >= box.x - 0.5 && b.y >= box.y - 0.5 && b.x + b.width <= box.x + box.width + 0.5
                           && b.y + b.height <= box.y + box.height + 0.5, name + " inside the row at " + w)
                    verify(b.y >= words.y + words.height - 0.5, name + " under the text at " + w)
                }
                verify(words.x >= box.x - 0.5 && words.y >= box.y - 0.5 && words.x + words.width <= box.x + box.width + 0.5
                       && words.y + words.height <= box.y + box.height + 0.5, "the text inside the row at " + w)
                const no = onGlass(find(offer, "dashSetupOfferNo"), main)
                const yes = onGlass(find(offer, "dashSetupOfferYes"), main)
                verify(no.x + no.width <= yes.x + 0.5, "the buttons don't overlap at " + w)
                verify(onGlass(pages, main).y + pages.height <= box.y - 8 + 0.5, "the pages end above the row at " + w)
            }
            main.width = 384
            verify(waitForPolish(main), "laid out")
            dash.setupOffer = false
            tryVerify(() => !offer.visible, 2000)
            verify(waitForPolish(main), "laid out")
            compare(onGlass(pages, main).y + pages.height, bottom, "the room is given back")

            tryCompare(list, "chosen", address, 2000, "the sole adapter")
            find(list, "connectGo").clicked()
            compare(find(settings, "uriField").text, address + "?profile=" + settings.picksPart.together.profile,
                    "the address Settings connects")
            tryVerify(() => !Bridge.connecting, 5000, "the desktop refuses a Bluetooth link")
        } finally {
            for (const p of settings.picksPart.pluginList)
                settings.rowActionsPart.removePlugin(p.sha256)
            settings.saveVehicles(VehicleBook.empty())
        }
    }

    function test_homeConnectsThroughSettings() {
        const main = mainAt(1280, 720)
        const settings = find(main.contentItem, "settingsPage")
        const home = find(main.contentItem, "homePage")
        main.gotoPage(Array.from(home.parent.children).indexOf(home))
        settings.connectFromPart.recentUris = ["mock://demo"]
        const list = find(home, "homeConnectList")
        tryCompare(list, "chosen", "mock://demo", 2000, "the recent address")
        find(list, "connectGo").clicked()
        tryVerify(() => Bridge.connected, 5000, "it connects")
        compare(settings.connectPart.uriField.text, "mock://demo", "through Settings' field")
        tryVerify(() => find(home, "homeSession").visible, 2000, "the session's card")
    }

    function test_aFreshPhoneListsItsPairedAdapters() {
        const main = phoneMain()
        const list = dashConnectListOn(main, [], [
            { name: "OBD adapter", address: "00:11:22:33:44:55", kind: "bt" },
            { name: "", address: "AA:BB:CC:DD:EE:FF", kind: "ble" }])
        tryVerify(() => findChild(list, "connectRow_1") !== null, 2000, "two rows")
        const first = find(list, "connectRow_0")
        compare(find(first, "connectRowAddress").text, "OBD adapter")
        compare(find(first, "connectRowKind").text, "Bluetooth")
        const second = find(list, "connectRow_1")
        compare(find(second, "connectRowAddress").text, "AA:BB:CC:DD:EE:FF", "no name: the address")
        compare(find(second, "connectRowKind").text, "Bluetooth LE")
        verify(!find(list, "connectRecent").visible, "no Recent group")
        verify(find(list, "connectAdapters").visible, "the Adapters group")
        compare(list.chosen, "", "two adapters: none chosen")
        verify(find(list, "connectPickHint").visible, "says to pick one")
        const go = find(list, "connectGo")
        verify(!go.enabled, "Connect waits for a pick")
        mouseClick(first)
        tryCompare(list, "chosen", "elm327://bt:00:11:22:33:44:55", 2000, "the tap")
        verify(go.enabled && go.highlighted, "then Connect is the primary")
        verify(!find(list, "connectPickHint").visible)
    }

    function test_withoutThePermissionTheListAsksAndWithoutScanningOffersRefresh() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["elm327://COM1"])
        compare(list.bluetoothAsks, 0, "nothing asked at the list's first show")
        list.bluetoothAvailable = true
        list.bluetoothPermission = "undetermined"
        verify(waitForPolish(main), "laid out")
        const allow = find(list, "connectAllow")
        verify(allow.visible && find(list, "connectBluetoothWhy").visible, "Allow, and why")
        compare(allow.text, "Allow")
        compare(list.bluetoothAsks, 0, "still nothing asked")
        mouseClick(allow)
        compare(list.bluetoothAsks, 1, "a tap asks")
        list.bluetoothNeedsSettings = true
        compare(allow.text, "Open settings", "asked no more: the settings")
        list.bluetoothNeedsSettings = false
        list.bluetoothPermission = "granted"
        list.bluetoothScan = true
        verify(waitForPolish(main), "laid out")
        verify(!allow.visible, "allowed: no Allow")
        verify(!find(list, "connectRefresh").visible, "a phone scans, so no Refresh")
        verify(find(list, "connectBluetoothNone").visible && find(list, "connectScan").visible,
               "nothing paired: where to pair, and Scan")
        list.bluetoothScan = false
        list.bluetoothPairing = "your system's Bluetooth settings"
        find(main.contentItem, "settingsPage").bluetoothAdapters =
            [{ name: "Headset", address: "AA:BB:CC:DD:EE:FF", kind: "bt", other: true }]
        verify(waitForPolish(main), "laid out")
        const none = find(list, "connectBluetoothNone")
        verify(none.visible, "nothing paired but a headset: where to pair")
        compare(none.text, "Pair an adapter in your system's Bluetooth settings, then Refresh")
        verify(!find(list, "connectScan").visible, "no BLE scan to offer")
        const refresh = find(list, "connectRefresh")
        verify(refresh.visible, "Refresh instead")
        const before = list.bluetoothAsks
        mouseClick(refresh)
        compare(list.bluetoothAsks, before + 1, "a tap lists again")
        find(main.contentItem, "settingsPage").bluetoothAdapters =
            [{ name: "OBD adapter", address: "00:11:22:33:44:55", kind: "bt" }]
        tryVerify(() => !none.visible, 2000, "one paired: its row instead")
        list.bluetoothAvailable = false
        list.bluetoothPermission = "unavailable"
    }

    function test_theDemoRowIsNeverTheDefaultAndASoleAdapterIs() {
        const main = phoneMain()
        Theme.developerMode = false
        const list = dashConnectListOn(main, [])
        tryVerify(() => findChild(list, "connectRow_0") !== null, 2000, "the demo row")
        compare(find(find(list, "connectRow_0"), "connectRowKind").text, "Demo data")
        compare(list.chosen, "", "nothing chosen with only the demo")
        verify(!find(list, "connectRow_0").checked)
        const hint = find(list, "connectPickHint")
        verify(hint.visible, "the hint shows with nothing chosen")
        compare(hint.text, "Pick a row, then connect", "it asks for a row, not an adapter")
        const go = find(list, "connectGo")
        compare(go.text, "Connect")
        verify(!go.enabled && !go.highlighted, "the demo is never chosen by default")
        try {
            find(main.contentItem, "settingsPage").serialPorts = [{ name: "COM9", device: "" }]
            tryVerify(() => findChild(list, "connectRow_1") !== null, 2000, "the port and the demo")
            compare(find(find(list, "connectRow_1"), "connectRowKind").text, "Demo data")
            compare(list.chosen, "elm327://COM9", "the one adapter")
            verify(find(list, "connectRow_0").checked, "its row marked")
            verify(go.enabled && go.highlighted && go.text === "Connect", "one tap connects")
            find(main.contentItem, "settingsPage").serialPorts =
                [{ name: "COM9", device: "" }, { name: "COM8", device: "" }]
            tryCompare(list, "chosen", "", 2000, "two: none chosen")
        } finally {
            Theme.developerMode = false
        }
    }

    function test_otherPairedDevicesSitUnderAFold() {
        const main = phoneMain()
        const list = dashConnectListOn(main, [], [
            { name: "OBD adapter", address: "00:11:22:33:44:55", kind: "bt" },
            { name: "Headset", address: "AA:BB:CC:DD:EE:FF", kind: "bt", other: true },
            { name: "Heart strap", address: "FF:FF:FF:FF:FF:FF", kind: "ble", other: true }])
        const fold = find(list, "connectOtherDevices")
        tryVerify(() => fold.visible, 2000, "the fold shows")
        compare(fold.text, "Other devices (2)")
        verify(findChild(list, "connectRow_0") !== null, "the adapter")
        compare(find(find(list, "connectRow_0"), "connectRowAddress").text, "OBD adapter")
        compare(find(find(list, "connectRow_1"), "connectRowKind").text, "Demo data")
        compare(findChild(list, "connectRow_2"), null, "the headset is hidden")
        fold.clicked()
        tryVerify(() => findChild(list, "connectRow_3") !== null, 2000, "opened")
        compare(find(find(list, "connectRow_2"), "connectRowAddress").text, "Headset")
        compare(fold.text, "Hide other devices (2)")
        find(list, "connectRow_2").clicked()
        tryCompare(list, "chosen", "elm327://bt:AA:BB:CC:DD:EE:FF", 2000, "still pickable")
        verify(!fold.enabled, "no Hide while the pick is inside")
        compare(fold.text, "Other devices (2)", "and it does not promise one")
        fold.clicked()
        tryCompare(list, "otherShown", true, 2000, "open while one of them is chosen")
        verify(findChild(list, "connectRow_2") !== null, "the picked row stays")
    }

    function test_withNoRecentOnlyLikelyAdaptersShowAndTheRestFold() {
        const main = phoneMain()
        const list = dashConnectListOn(main, [], [
            { name: "Kitchen speaker", address: "AA:BB:CC:DD:EE:FF", kind: "bt", likely: false },
            { name: "Adapter", address: "00:11:22:33:44:55", kind: "bt", likely: true },
            { name: "Far BLE", address: "00:00:00:00:00:00", kind: "ble", likely: true, rssi: -90 },
            { name: "Near BLE", address: "FF:FF:FF:FF:FF:FF", kind: "ble", likely: true, rssi: -40 }])
        const fold = find(list, "connectOtherDevices")
        tryVerify(() => fold.visible, 2000, "the fold shows")
        compare(fold.text, "Other devices (1)")
        compare(list.adapterRows.slice(0, 3).map(r => r.title), ["Adapter", "Near BLE", "Far BLE"],
                "signal orders only the BLE rows")
        fold.clicked()
        tryVerify(() => findChild(list, "connectRow_4") !== null, 2000, "the folded row is a row")
        compare(find(find(list, "connectRow_4"), "connectRowAddress").text, "Kitchen speaker")
        find(list, "connectRow_4").clicked()
        tryCompare(list, "chosen", "elm327://bt:AA:BB:CC:DD:EE:FF", 2000, "selectable")
    }

    function test_theReconnectOnOpenTakesARealAdapterOnly() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        settings.connectFromPart.recentUris = ["mock://demo", "replay://x.csv", "elm327://COM9"]
        compare(settings.reconnectUri(), "elm327://COM9", "the demo and a recording are passed over")
        settings.connectFromPart.recentUris = ["mock://demo", "replay://x.csv"]
        compare(settings.reconnectUri(), "", "nothing real, nothing to try")
        verify(!settings.connectLast, "off by default")
        settings.connectLastOffer = true
        settings.setConnectLast(true)
        verify(settings.connectLast && !settings.connectLastOffer, "answered: on, and asked no more")
        settings.setConnectLast(false)
    }

    function test_aRecentFoldsTheRestIntoOtherDevices() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["elm327://bt:00:11:22:33:44:55"], [
            { name: "Adapter", address: "00:11:22:33:44:55", kind: "bt", likely: true },
            { name: "Other adapter", address: "AA:BB:CC:DD:EE:FF", kind: "bt", likely: true }])
        const fold = find(list, "connectOtherDevices")
        tryVerify(() => fold.visible, 2000, "the fold shows")
        compare(fold.text, "Other devices (1)")
        compare(list.recentRows.length, 1, "Recent first")
        compare(list.otherRows[0].title, "Other adapter")
    }

    function test_aRecentAddressOfAListedDeviceTakesItsName() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["elm327://COM9?profile=raw"])
        list.adapters = [{ uri: "elm327://COM9", title: "Bench adapter", kind: "ELM327 adapter" }]
        verify(waitForPolish(main), "laid out")
        const row = find(list, "connectRow_0")
        compare(find(row, "connectRowAddress").text, "Bench adapter")
        compare(find(row, "connectRowKind").text, "ELM327 adapter")
        compare(list.recentRows[0].detail.indexOf("elm327://COM9") >= 0, true, "the address is its detail")
        compare(find(list, "connectAdapters").visible, true)
    }

    function test_aDviRecentOfAPairedDeviceTakesItsNameAndKeepsItsAddress() {
        const main = phoneMain()
        const dvi = "dvi://bt:00:11:22:33:44:55?baud=500000"
        const list = dashConnectListOn(main, [dvi], [
            { name: "OBDX Pro", address: "00:11:22:33:44:55", kind: "bt", likely: true },
            { name: "Other adapter", address: "AA:BB:CC:DD:EE:FF", kind: "bt", likely: true }])
        compare(list.recentRows.length, 1)
        compare(list.recentRows[0].title, "OBDX Pro", "named by its paired device")
        compare(list.recentRows[0].uri, dvi, "its own address")
        compare(list.adapterRows.filter(r => r.adapter && r.demo !== true).length, 0, "not shown twice")
        compare(list.otherRows.map(r => r.title), ["Other adapter"], "the rest fold")
        compare(list.chosen, dvi)
    }

    function test_twoSchemesOfOnePairedDeviceKeepTheirOwnScheme() {
        const main = phoneMain()
        const elm = "elm327://bt:00:11:22:33:44:55"
        const dvi = "dvi://bt:00:11:22:33:44:55"
        const list = dashConnectListOn(main, [elm, dvi], [
            { name: "OBDX Pro", address: "00:11:22:33:44:55", kind: "bt", likely: true }])
        compare(list.recentRows.length, 2)
        compare(list.recentRows[0].title, "OBDX Pro")
        compare(list.recentRows[1].title, "OBDX Pro")
        verify(list.recentRows[0].kind !== list.recentRows[1].kind, "the dvi:// recent keeps its own kind")
        compare(list.recentRows[1].kind, "OBDX Pro in DVI")
    }

    function test_twoRecentsOnOneAdapterReadDifferentOnAPhone() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["elm327://COM9", "elm327://COM9?profile=raw",
                                              "elm327://COM9?profile=uds-generic&did=F190:text"])
        find(main.contentItem, "settingsPage").serialPorts = [{ name: "COM9", device: "" }]
        tryVerify(() => findChild(list, "connectRow_2") !== null
                        && find(findChild(list, "connectRow_0"), "connectRowKind").text === "Default",
                  2000, "the profile's word where the kind goes")
        verify(Theme.compact, "a phone's form")
        const words = [0, 1, 2].map(i => find(findChild(list, "connectRow_" + i), "connectRowKind").text)
        compare(words, ["Default", "Raw", "UDS DIDs"])
        const names = [0, 1, 2].map(i => findChild(list, "connectRow_" + i).Accessible.name)
        verify(names[0] !== names[1] && names[1] !== names[2] && names[0] !== names[2],
               "each row has a name of its own: " + names.join(" | "))
        list.recents = ["elm327://COM9"]
        tryVerify(() => find(findChild(list, "connectRow_0"), "connectRowKind").text !== "Default",
                  2000, "a lone recent keeps its kind")
    }

    function test_dashsConnectListConnectsTheChosenAddress() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        const list = dashConnectListOn(main, ["mock://newest", "elm327://bt:00:11:22:33:44:55",
                                              "mock://older"])
        const first = find(list, "connectRow_0")
        const second = find(list, "connectRow_1")
        verify(first.checked, "the newest is chosen")
        verify(find(first, "connectRowMark").visible, "and marked")
        verify(!find(second, "connectRowMark").visible)
        compare(find(first, "connectRowAddress").text, "mock://newest")
        compare(find(first, "connectRowKind").text, "Demo data")
        compare(find(second, "connectRowAddress").text, "elm327://bt:…:44:55", "the short form")
        compare(find(list, "connectGo").text, "Connect")
        verify(find(list, "connectGo").highlighted, "a chosen row: Connect is the list's primary")

        const third = find(list, "connectRow_2")
        mouseClick(third)
        tryVerify(() => third.checked && !first.checked, 2000, "a tap chooses the row")
        mouseClick(third)
        wait(0)
        verify(third.checked, "a second tap keeps it chosen")

        mouseClick(find(list, "connectGo"))
        tryVerify(() => Bridge.connected, 5000, "the chosen address connects")
        compare(Bridge.currentUri, "mock://older")
        compare(JSON.stringify(settings.connectFromPart.recentUris), JSON.stringify(
                    ["mock://newest", "elm327://bt:00:11:22:33:44:55", "mock://older"]),
                "the mock is never kept: the list as it was")
        compare(find(settings, "uriField").text, "mock://older", "Settings shows it")
        const dash = find(main.contentItem, "dashboardPage")
        tryVerify(() => findChild(dash, "dashConnectList") === null, 2000, "a session ends the list")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        tryVerify(() => findChild(dash, "dashConnectList") !== null, 2000, "the list returns")
        const again = findChild(dash, "dashConnectList")
        tryVerify(() => findChild(again, "connectRow_2") !== null, 2000, "its rows")
        verify(find(again, "connectRow_2").checked, "the tap still stands")
        compare(find(find(again, "connectRow_2"), "connectRowAddress").text, "mock://older")
    }

    function test_theConnectListWaitsWhileASessionStartsOrEndsAndOtherAddressOpensSettings() {
        const main = phoneMain()
        const dash = find(main.contentItem, "dashboardPage")
        const list = dashConnectListOn(main, ["mock://demo"])
        const go = find(list, "connectGo")
        verify(go.enabled, "ready")
        go.clicked()
        verify(Bridge.connecting, "the connect is under way")
        verify(!go.enabled, "Connect waits")
        verify(!find(list, "connectRow_0").enabled, "a row waits")
        verify(!find(list, "connectOther").enabled, "Other address waits")
        compare(go.text, "Connecting…")
        tryVerify(() => Bridge.connected, 5000, "connected")

        Bridge.disconnectSession()
        verify(Bridge.disconnecting, "the teardown is under way")
        const back = findChild(dash, "dashConnectList")
        verify(back !== null, "the list is back at once")
        verify(!find(back, "connectGo").enabled, "Connect waits")
        verify(!find(back, "connectRow_0").enabled, "a row waits")
        compare(find(back, "connectGo").text, "Disconnecting…")
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        tryVerify(() => find(back, "connectGo").enabled, 2000, "and it's ready again")
        const settings = find(main.contentItem, "settingsPage")
        mouseClick(find(back, "connectOther"))
        tryCompare(main, "currentPage", main.settingsPage, 2000)
        tryCompare(settings, "shownKey", "connection", 2000)
    }

    function test_aRelayStopsTheListsConnect() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["mock://demo"])
        const go = find(list, "connectGo")
        verify(go.enabled)
        const note = find(list, "connectRelayNote")
        verify(!note.visible, "nothing to say before the relay")
        compare(Relay.start("elm327://bt:00:11:22:33:44:55", 0), "", "the relay starts")
        tryVerify(() => !go.enabled, 2000, "no connect while it runs")
        tryVerify(() => note.visible, 2000, "and the list says why")
        compare(note.text, "Stop the relay to connect")
        verify(find(list, "connectOther").enabled, "Other address... still opens Settings")
        Relay.stop()
        tryVerify(() => go.enabled, 2000, "and again after")
        verify(!note.visible, "the words go with the relay")
    }

    function vehicleWith(label, uri) {
        const doc = VehicleBook.add(VehicleBook.empty(), label)
        return uri === "" ? doc : VehicleBook.rememberUri(doc, uri)
    }

    function rowIs(list, index, uri) {
        const row = findChild(list, "connectRow_" + index)
        return row !== null && row.checked && find(row, "connectRowAddress").text === uri
    }

    function test_theChosenRowIsThePickedVehiclesAddress() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        const list = dashConnectListOn(main, ["elm327://COM1", "elm327://COM2"])
        verify(rowIs(list, 0, "elm327://COM1"), "no vehicle: the newest")

        settings.vehicles = vehicleWith("Daily driver", "elm327://COM2")
        tryVerify(() => rowIs(list, 1, "elm327://COM2"), 2000, "its address, not the newest")
        compare(list.chosen, "elm327://COM2")

        settings.vehicles = vehicleWith("Weekend car", "elm327://COM9")
        tryVerify(() => rowIs(list, 0, "elm327://COM9"), 2000, "listed first when it isn't recent")
        tryCompare(list, "chosen", "elm327://COM9")
        compare(JSON.stringify(settings.connectFromPart.recentUris),
                JSON.stringify(["elm327://COM1", "elm327://COM2"]),
                "listing it writes nothing to the recent addresses")

        settings.vehicles = vehicleWith("New car", "")
        tryVerify(() => rowIs(list, 0, "elm327://COM1"), 2000, "none saved: the newest")
    }

    function test_aTappedRowOutranksTheVehiclesAddressUntilANewListComes() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        const list = dashConnectListOn(main, ["elm327://COM1", "elm327://COM2", "elm327://COM3"])
        settings.vehicles = vehicleWith("Daily driver", "elm327://COM2")
        tryVerify(() => rowIs(list, 1, "elm327://COM2"), 2000, "its address")
        mouseClick(find(list, "connectRow_0"))
        tryVerify(() => rowIs(list, 0, "elm327://COM1"), 2000, "the tap stands")
        compare(list.chosen, "elm327://COM1")
        settings.vehicles = vehicleWith("Weekend car", "elm327://COM2")
        wait(0)
        verify(rowIs(list, 0, "elm327://COM1"), "the same address changes nothing")
        settings.vehicles = vehicleWith("Other car", "elm327://COM3")
        tryVerify(() => rowIs(list, 2, "elm327://COM3"), 2000, "another vehicle's address replaces the tap")
        settings.vehicles = vehicleWith("No address", "")
        mouseClick(find(list, "connectRow_1"))
        tryVerify(() => rowIs(list, 1, "elm327://COM2"), 2000, "the tap")
        settings.connectFromPart.recentUris = ["elm327://COM9", "elm327://COM1", "elm327://COM2", "elm327://COM3"]
        tryVerify(() => rowIs(list, 0, "elm327://COM9"), 2000, "a new list drops the tap: the newest again")
        compare(list.chosen, "elm327://COM9")
    }

    function test_theLogsBackArrowReturnsWhereTheLogCameFrom_data() {
        return [{ tag: "Settings", from: 6, name: "Back to Settings", to: 6 },
                { tag: "no tab", from: 0, name: "Back to Dash", to: 1 },
                { tag: "Home in the drawer", from: 0, name: "Back to Home", to: 0, side: true }]
    }
    function test_theLogsBackArrowReturnsWhereTheLogCameFrom(data) {
        const main = phoneMain()
        if (data.side) {
            main.width = 832
            main.height = 384
            tryCompare(main, "navForm", "drawer")
        }
        const settings = find(main.contentItem, "settingsPage")
        const log = find(main.contentItem, "logPage")
        main.gotoPage(data.from)
        main.openLog()
        compare(main.currentPage, main.logPage, "the Log")
        verify(waitForPolish(main), "laid out")
        const back = find(log, "logBack")
        verify(back.visible, "the arrow beside the tab bar")
        compare(back.Accessible.name, data.name)
        const top = back.mapToItem(main.contentItem, 0, 0)
        const bottom = back.mapToItem(main.contentItem, back.width, back.height)
        verify(bottom.y - top.y >= 47.5 && bottom.x - top.x >= 47.5,
               "a touch's size: " + (bottom.x - top.x) + " x " + (bottom.y - top.y))
        verify(top.x < 24, "at the left edge: " + top.x)
        mouseClick(back)
        compare(main.currentPage, data.to, "back")
        if (data.from === main.settingsPage)
            compare(settings.pageKey, "", "Settings' list")
    }

    function test_aFailedConnectFromTheListSaysWhyOffersTheLogAndChangesNothing() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        Theme.developerMode = true
        const log = find(main.contentItem, "logPage")
        log.view = "frames"
        try {
            const refused = "mock://demo?profile=no-such-profile"
            const list = dashConnectListOn(main, [refused, "mock://demo"])
            const show = find(list, "connectShowLog")
            const error = find(list, "connectError")
            verify(!show.visible && !error.visible, "no failure, no Show log, nothing to say")
            mouseClick(find(list, "connectGo"))
            tryVerify(() => show.visible && error.visible && error.text !== "", 5000, "the bridge's words")
            verify(!Bridge.connected)
            compare(JSON.stringify(settings.connectFromPart.recentUris), JSON.stringify([refused, "mock://demo"]),
                    "a failed connect writes nothing")
            verify(show.height >= Theme.touchTarget - 0.5, "a touch's size: " + show.height)
            const right = show.mapToItem(main.contentItem, show.width, 0).x
            verify(right <= main.contentItem.width + 0.5, "inside the glass: " + right)
            mouseClick(show)
            tryCompare(main, "currentPage", main.logPage, 2000, "the Log")
            verify(!log.showingFrames, "the activity, not the frames")
            const text = find(log, "activityLog")
            compare(text.cursorPosition, text.length, "at its newest line")
            verify(main.goBack(), "Back is taken")
            compare(main.currentPage, main.dashboardPage, "back on Dash")
            const second = find(list, "connectRow_1")
            mouseClick(second)
            tryVerify(() => second.checked, 2000)
            mouseClick(find(list, "connectGo"))
            tryVerify(() => Bridge.connected, 5000, "the other connects")
        } finally {
            Theme.developerMode = false
            log.view = "activity"
        }
    }

    function test_theConnectListGoesInEditModeAndOnTheDesktopForm() {
        const main = phoneMain()
        const list = dashConnectListOn(main, ["mock://demo"])
        const dash = find(main.contentItem, "dashboardPage")
        verify(list.visible)
        dash.startEditing()
        tryVerify(() => findChild(dash, "dashConnectList") === null, 2000, "edit mode's own panels")
        dash.stopEditing()
        tryVerify(() => findChild(dash, "dashConnectList") !== null, 2000, "back after Done")
        dash.form = "desktop"
        tryVerify(() => findChild(dash, "dashConnectList") === null, 2000, "the desktop keeps Home")
    }

    function test_aConnectInTheListsFirstRefreshComesAfterTheListLoads() {
        const main = phoneMain()
        const dash = find(main.contentItem, "dashboardPage")
        const loaded = []
        let said = "not run"
        const connectInTheRefresh = () => {
            const panels = dash.pages.map((p, i) => find(find(dash, "dashPage_" + i), "dashPanel"))
            loaded.push(panels.every(l => !l.active || l.item !== null))
            if (loaded.length === 1)
                said = Harness.connectNow("mock://demo")
        }
        dash.connectListShown.connect(connectInTheRefresh)
        try {
            dash.form = "phone"
            tryVerify(() => loaded.length > 0, 2000, "the list's first refresh runs")
            verify(loaded[0], "every list had loaded before the refresh")
            compare(said, "", "the connect inside the refresh")
            tryVerify(() => findChild(dash, "dashConnectList") === null, 2000, "the session ends the list")
            verify(Bridge.connected)
        } finally {
            dash.connectListShown.disconnect(connectInTheRefresh)
        }
    }

    function test_theConnectListFitsAPhone_data() {
        return [{ tag: "320 upright", w: 320, h: 640 }, { tag: "on its side", w: 832, h: 384 }]
    }

    function test_theConnectListFitsAPhone(data) {
        const main = phoneMain()
        main.width = data.w
        main.height = data.h
        verify(waitForPolish(main), "laid out")
        const uris = []
        for (let i = 0; i < 5; ++i)
            uris.push("mock://a-long-name-for-an-adapter-that-cannot-fit-in-its-row-" + i)
        const list = dashConnectListOn(main, uris)
        tryVerify(() => list.width > 0 && find(list, "connectRow_4").width > 0, 2000)
        waitForRendering(main.contentItem)
        const out = pastTheEdge(list, main.contentItem, [])
        compare(out.length, 0, "past " + main.contentItem.width + " px: " + out.join(", "))
        const targets = [find(list, "connectGo"), find(list, "connectOther")]
        for (let i = 0; i < 5; ++i)
            targets.push(find(list, "connectRow_" + i))
        for (const t of targets) {
            const r = onGlass(t, main)
            verify(r.height >= 48 - 0.5, t.objectName + " is " + r.height + " tall")
            verify(r.width >= 48 - 0.5, t.objectName + " is " + r.width + " wide")
        }
        if (data.w < 500)
            verify(find(find(list, "connectRow_0"), "connectRowAddress").truncated, "the address elides")
        const view = find(main.contentItem, "dashPage_0")
        verify(view.contentHeight > list.height, "the gauges follow the list in the page")
        const under = find(view, "dashPanelSurface").mapToItem(list, 0, 0).y
        verify(under >= list.height, "the joined panel starts " + under + " down a list "
               + list.height + " tall")
    }

    function test_theReportsPagesAndTheDashboardTakeSettingsVehicles() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        const folder = Harness.recordingFixtures + "/findings"
        find(main.contentItem, "settingsPage").vehicles = { salt: "", picked: "v1", list: [{
            id: "v1", label: "Daily driver", vinKey: "", uri: "", plotted: [], unplotted: [],
            picks: [], own: "", baseline: folder }] }
        compare(find(main.contentItem, "diagnosticsPage").baselineFolder, folder)
        compare(find(main.contentItem, "recordingsPage").baselineFolder, folder)
        const settings = find(main.contentItem, "settingsPage")
        const dash = find(main.contentItem, "dashboardPage")
        verify(settings.importPart.importFile(Harness.writeExamplePlugin("main-sets.havne-plugin.json")))
        try {
            settings.vehicles = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Desk car"),
                                                     ["plugin.example-sim.my2019"])
            compare(JSON.stringify(dash.pickedSets),
                    JSON.stringify([{ profile: "plugin.example-sim.my2019",
                                      name: "Example: the simulated car", variant: "my2019" }]))
            compare(dash.profileNames["plugin.example-sim.base"], "Example: the simulated car")
            compare(dash.offlineUri, settings.uriPart.offlineUri)
        } finally {
            for (const p of settings.picksPart.pluginList)
                settings.rowActionsPart.removePlugin(p.sha256)
            settings.saveVehicles(VehicleBook.empty())
        }
    }

    function test_theDesktopsPhoneFrameIsCenteredAndEndsWithDone() {
        const main = mainAt(1100, 800)
        const dash = find(main.contentItem, "dashboardPage")
        const frame = find(main.contentItem, "dashFrame")
        main.gotoPage(1)
        verify(waitForPolish(main), "laid out")
        dash.startEditing()
        verify(waitForPolish(main), "laid out")
        compare(dash.width, frame.width)
        const sw = find(dash, "dashPhoneSwitch")
        verify(sw.visible)
        mouseClick(sw)
        verify(dash.phoneEdit, "the switch is on")
        verify(waitForPolish(main), "laid out")
        compare(dash.width, 384)
        compare(dash.x, (frame.width - 384) / 2)
        verify(find(frame, "dashFrameEdge").visible)
        dash.stopEditing()
        verify(waitForPolish(main), "laid out")
        compare(dash.width, frame.width)
        verify(!find(frame, "dashFrameEdge").visible)
    }
}
