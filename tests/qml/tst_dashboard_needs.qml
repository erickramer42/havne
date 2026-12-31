import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "DashboardNeeds"
    when: windowShown

    Component { id: mainComponent; Main {} }

    property var settings: null
    property var bookBefore: null

    function init() {
        failOnWarning(new RegExp("^qrc:/qt/qml/App/"))
    }

    function cleanup() {
        WriteGuard.heldForTesting = false
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        for (const p of Bridge.plugins())
            Bridge.removePlugin(p.sha256)
        if (settings !== null && bookBefore !== null)
            settings.saveVehicles(bookBefore)
        settings = null
        bookBefore = null
        Harness.clearFakeKnobs()
    }

    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }

    function press(item) {
        for (let p = item; p !== null; p = p.parent)
            waitForItemPolished(p)
        mouseClick(item)
    }

    function extrasText() {
        return JSON.stringify({ havne_signals: 1, name: "Extras", source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: "a", name: "A", read: { service: "22", number: "D100" },
                                   field: { byte: 0, bits: 8 } }] })
    }

    function keptExtras() {
        const r = Bridge.keepSignalText(extrasText(), "", "", "")
        verify(r.ok, r.words)
        return r.profiles[0]
    }

    function dashOf(main, book) {
        settings = find(main.contentItem, "settingsPage")
        bookBefore = settings.vehicles
        settings.saveVehicles(book)
        const dash = find(main.contentItem, "dashboardPage")
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [{ kind: "digital", w: 2, h: 4, label: "A", refs: ["key:a"],
                                             unit: "", options: {} }] }]
        dash.doc = d
        main.gotoPage(main.dashboardPage)
        return dash
    }

    function test_aVehicleChosenWhileNoneIsPickedYieldsToOnePickedLater() {
        const profile = keptExtras()
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        const two = VehicleBook.add(VehicleBook.add(VehicleBook.empty(), "Bench"), "Spare car")
        const dash = dashOf(main, VehicleBook.pick(two, ""))
        const part = dash.needsPart
        part.open()
        verify(part.whichFirst, "None picked")
        press(find(dash, "needsVehicle_v2"))
        compare(find(dash, "needsPick").text, "Pick for Spare car")
        press(find(dash, "needsClose"))
        settings.ownPart.pickVehicle("v1")
        part.open()
        compare(part.forVehicle.id, "v1", "the vehicle picked under Settings")
        const pick = find(dash, "needsPick")
        compare(pick.text, "Pick for Bench")
        press(pick)
        compare(settings.pickedVehicle.id, "v1", part.note)
        verify(settings.pickedVehicle.picks.indexOf(profile) >= 0, "Bench gets the pick: " + part.note)
        compare(VehicleBook.find(settings.vehicles, "v2").picks.indexOf(profile), -1, "Spare car doesn't")
    }

    function test_aReconnectTheWriteGuardHoldsPicksNothingAndFreesThePanel() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const profile = keptExtras()
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        const dash = dashOf(main, VehicleBook.add(VehicleBook.empty(), "Bench"))
        compare(Harness.connectNow("j2534://" + Harness.fakeDllPath + "?identify=0&diagnose=0&gap=150"), "",
                "the fake connects")
        const cell = find(dash, "dashCell_0_0")
        tryVerify(() => cell.note === "needs Extras", 3000, cell.note)
        mouseClick(cell)
        const part = dash.needsPart
        const pick = find(dash, "needsPick")
        verify(pick.visible, part.refusal)
        press(pick)
        compare(part.step, "asking")
        WriteGuard.heldForTesting = true
        press(find(dash, "needsYes"))
        compare(main.writeAsked, "disconnect", "the guard asks as at any disconnect")
        find(main.contentItem, "writeKeep").clicked()
        verify(Bridge.connected, "the session stays")
        compare(part.step, "")
        compare(part.note, "An operation is running: pick or reconnect once it ends")
        compare(settings.pickedVehicle.picks.indexOf(profile), -1, "nothing is picked")
        WriteGuard.heldForTesting = false
        verify(pick.visible && pick.enabled, "the panel is usable again")

        press(pick)
        compare(part.step, "asking")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        press(find(dash, "needsYes"))
        compare(part.step, "")
        compare(part.note, "The session ended before the answer, so nothing is picked")
        compare(settings.pickedVehicle.picks.indexOf(profile), -1)
    }

    function test_aPickFromTheDashboardReconnectsAndTheConsentIsAskedAsAtAnyConnect() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        settings = find(main.contentItem, "settingsPage")
        bookBefore = settings.vehicles
        settings.saveVehicles(VehicleBook.add(VehicleBook.empty(), "Bench"))
        const dash = find(main.contentItem, "dashboardPage")
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [{ kind: "digital", w: 2, h: 4, label: "Oil", refs: ["key:oil_temp"],
                                             unit: "", options: {} },
                                           { kind: "digital", w: 2, h: 4, label: "A", refs: ["key:a"],
                                             unit: "", options: {} }] }]
        dash.doc = d
        main.gotoPage(main.dashboardPage)
        const address = "j2534://" + Harness.fakeDllPath + "?identify=0&diagnose=0&gap=150"
        compare(Harness.connectNow(address), "", "the fake connects")
        const cell = find(dash, "dashCell_0_0")
        tryVerify(() => cell.note === "needs a plugin", 3000, cell.note)
        mouseClick(cell)
        compare(dash.panel, "needs")
        const part = dash.needsPart
        verify(find(dash, "needsAbsent").visible)
        verify(find(dash, "needsImport").visible && find(dash, "needsImport").enabled, "Import... while a session runs")
        verify(!find(dash, "needsPick").visible, "nothing to pick yet")

        verify(part.importFrom(Harness.pluginFixture("talker3.json")), part.note)
        compare(part.note, "A plugin that asks, with its publisher 1.0.0 added",
                "Settings' import, which picks nothing while a session runs")
        tryVerify(() => cell.note === "needs A plugin that asks, with its publisher", 3000, cell.note)
        compare(part.toPick.length, 1)
        const profile = part.toPick[0].profile
        compare(settings.pickedVehicle.picks.indexOf(profile), -1)
        const pick = find(dash, "needsPick")
        verify(pick.visible)
        compare(pick.text, "Pick and reconnect")
        press(pick)
        compare(part.step, "asking")
        compare(find(dash, "needsQuestion").text,
                "Pick A plugin that asks, with its publisher for Bench and reconnect? This session ends")
        verify(Bridge.connected, "nothing ends before the answer")
        press(find(dash, "needsNo"))
        compare(part.step, "", "Don't keeps the session")
        verify(Bridge.connected)
        compare(settings.pickedVehicle.picks.indexOf(profile), -1, "and picks nothing")
        press(pick)
        compare(part.step, "asking")
        verify(part.importFrom(Harness.writeScratchFile("needs-extras.json", extrasText())), part.note)
        compare(find(dash, "needsQuestion").text,
                "Pick A plugin that asks, with its publisher and Extras for Bench and reconnect? This session ends",
                "an import while the question waits")
        const extras = part.toPick[1].profile
        press(find(dash, "needsYes"))
        verify(part.step === "leaving" || part.step === "joining",
               "the answer starts the reconnect: " + [part.step, part.note, part.offered, part.refusal,
                                                     part.needs.rows.length, Bridge.connected].join(" / "))

        tryVerify(() => Bridge.consent.waiting || part.step === "", 15000, "the connect asks or ends")
        verify(Bridge.consent.waiting, "the connect asks for consent: " + part.note + "; " + Bridge.currentUri)
        verify(settings.pickedVehicle.picks.indexOf(profile) >= 0, "picked for Bench")
        verify(settings.pickedVehicle.picks.indexOf(extras) >= 0, "and the import the question named")
        verify(main.consentOpen, "the consent screen shows")
        const screen = find(main.contentItem, main.isCompact ? "consentPageView" : "consentDialog")
        mouseClick(find(screen, "consentDecline"))
        tryVerify(() => Bridge.connected && !Bridge.connecting, 15000, "Decline still connects")
        verify(Bridge.currentUri.startsWith(address), "the same address: " + Bridge.currentUri)
        verify(Bridge.currentUri !== address, "read with the vehicle's set: " + Bridge.currentUri)
        tryVerify(() => part.note.startsWith("Reconnected, reading "), 5000, part.note)
        wait(1500)
        verify(Bridge.consent.conversations.every(c => c.state !== "talking"), "data only")
        verify(!cell.needsShown, "the gauge has its signal")
    }
}
