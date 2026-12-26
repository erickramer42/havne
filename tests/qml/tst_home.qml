
import QtQuick
import QtTest
import App
import AppTest
TestCase {
    id: testCase
    name: "Home"
    when: windowShown

    Component {
        id: pageComponent
        HomePage {}
    }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
    }

    function cleanup() {
        Theme.developerMode = false
        Theme.compact = false
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
    }

    SignalSpy {
        id: connectSpy
        signalName: "connectToUri"
    }

    readonly property var someAdapters: [
        { uri: "j2534://Vendor A", title: "Vendor A", kind: "J2534 adapter" },
        { uri: "elm327://COM3", title: "COM3", kind: "Serial port" }]

    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }

    function createPage(w, h) {
        const page = createTemporaryObject(pageComponent, testCase.parent,
                                           { width: w, height: h })
        verify(page, "Home loads")
        return page
    }

    function pastTheEdge(item, page, out) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible || child.width <= 0)
                continue
            const right = child.mapToItem(page, child.width, 0).x
            if (right > page.width + 0.5)
                out.push((child.objectName || child.text || String(child))
                         + " at " + Math.round(right))
            pastTheEdge(child, page, out)
        }
        return out
    }

    function test_homeIsTheConnectList() {
        const page = createPage(1280, 720)
        page.recents = ["elm327://COM9"]
        page.adapters = someAdapters
        const list = find(page, "homeConnectList")
        verify(list.visible, "the list")
        verify(!find(page, "homeSession").visible, "no session card")
        const fold = find(list, "connectOtherDevices")
        tryVerify(() => fold.visible, 2000, "with a recent, the two adapters fold")
        compare(fold.text, "Other devices (2)")
        compare(findChild(list, "connectRow_2"), null, "folded")
        fold.clicked()
        tryVerify(() => findChild(list, "connectRow_3") !== null, 2000, "the recent, the demo and two adapters")
        compare(find(find(list, "connectRow_2"), "connectRowAddress").text, "Vendor A")
        compare(find(find(list, "connectRow_2"), "connectRowKind").text, "J2534 adapter")
        compare(list.chosen, "elm327://COM9", "the newest recent")
        const column = find(page, "homeColumn")
        compare(column.width, 560)
        fuzzyCompare(column.x, (1280 - 560) / 2, 1, "centered")
        compare(find(page, "homeCoreVersion").text, "core " + Bridge.coreVersion)
        compare(find(page, "homeHint").text,
                "Connect from here. An adapter reads the vehicle's picked plugin; choose anything else "
                + "under Settings > Connection. To play a recording back, open Recordings.")
        const logo = find(page, "homeLogo")
        verify(logo.visible, "the logo")
        verify(logo.mapToItem(page, 0, logo.height).y <= list.mapToItem(page, 0, 0).y,
               "above the list")

        page.profileWords = { "elm327://COM9": "obd2 + Daily driver extras",
                              "j2534://Vendor A": "obd2 + Daily driver extras" }
        const recent = find(list, "connectRow_0")
        compare(find(recent, "connectRowKind").text, "ELM327 adapter · obd2 + Daily driver extras")
        compare(recent.Accessible.name, "elm327://COM9, ELM327 adapter, obd2 + Daily driver extras")
        compare(find(find(list, "connectRow_2"), "connectRowKind").text,
                "J2534 adapter · obd2 + Daily driver extras")
        const plain = find(list, "connectRow_3")
        compare(find(plain, "connectRowKind").text, "Serial port", "no word, the kind alone")
        compare(plain.Accessible.name, "COM3, Serial port")
        Theme.compact = true
        compare(find(recent, "connectRowKind").text, "obd2 + Daily driver extras")
        compare(find(plain, "connectRowKind").text, "Serial port")
        Theme.compact = false

        page.profileWords = { "elm327://COM9": "obd2 + " + "A plugin with a long name ".repeat(8) }
        const kind = find(recent, "connectRowKind")
        tryVerify(() => kind.truncated, 2000, "the word is cut")
        verify(kind.mapToItem(recent, kind.width, 0).x <= recent.width + 0.5, "inside its row")
        const address = find(recent, "connectRowAddress")
        verify(address.implicitWidth <= recent.width * 0.5, "an address that fits half the row")
        verify(address.width >= address.implicitWidth - 0.5,
               "the address is whole: " + address.width + " of " + address.implicitWidth)
        verify(!address.truncated)
    }

    function test_theSessionDetailNamesTheVehicleAndPlugin() {
        const page = createPage(1280, 720)
        page.profileNames = { "plugin.daily-extras.base": "Daily driver extras" }
        compare(page.profileOf("elm327://COM3?profile=plugin.daily-extras.base"), "Daily driver extras")
        compare(page.profileOf("elm327://COM3?poll=0C&profile=raw"), "raw", "any other by its own")
        compare(page.profileOf("elm327://COM3?profile=plugin.gone.base"), "plugin.gone.base")
        compare(page.profileOf("mock://demo"), "default")

        const card = find(page, "homeSession")
        const detail = find(card, "homeSessionDetail")
        page.profileNames = { "mock": "Daily driver extras" }
        Bridge.vehicleLabel = "Project car"
        compare(Harness.connectNow("mock://demo?profile=mock"), "", "connects")
        tryVerify(() => card.visible, 5000, "the card")
        verify(detail.text.startsWith("Project car · Daily driver extras · since "), detail.text)
        verify(!detail.text.includes("Profile"), detail.text)
        page.profileNames = ({})
        tryVerify(() => detail.text.startsWith("Profile mock · Project car · since "), 2000, detail.text)
        Bridge.vehicleLabel = ""
    }

    function test_homeConnectsTheChosenRow() {
        const page = createPage(1280, 720)
        page.recents = []
        page.adapters = someAdapters
        connectSpy.target = page
        connectSpy.clear()
        const list = find(page, "homeConnectList")
        tryVerify(() => findChild(list, "connectRow_1") !== null, 2000, "two adapters")
        compare(list.chosen, "", "two: none chosen")
        verify(!find(list, "connectGo").enabled, "Connect waits")
        find(list, "connectRow_1").clicked()
        compare(page.tapped, "elm327://COM3", "Home keeps the tap")
        find(list, "connectGo").clicked()
        compare(connectSpy.count, 1)
        compare(connectSpy.signalArguments[0][0], "elm327://COM3")
    }

    function test_homeShowsTheSessionOnceConnected() {
        const page = createPage(1280, 720)
        const card = find(page, "homeSession")
        verify(!card.visible, "no session: no card")
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        tryVerify(() => card.visible, 5000, "the card")
        verify(!find(page, "homeConnectList").visible, "the list gives way")
        verify(find(page, "homeLogo").visible, "the logo stays")
        compare(find(card, "linkLabel").text, Theme.linkLabel(Bridge.linkState))
        compare(find(card, "homeSessionAddress").text, SessionLabel.address(Bridge.uriLabel))
        verify(find(card, "homeSessionDetail").text.startsWith("Profile default · since "),
               find(card, "homeSessionDetail").text)
        const dash = find(card, "homeDashboard")
        verify(!dash.highlighted && !dash.flat, "Dashboard is secondary")
        const off = find(card, "homeDisconnect")
        verify(off.flat, "ending a session is quiet")
        off.clicked()
        tryVerify(() => !card.visible && find(page, "homeConnectList").visible, 5000, "the list again")
    }

    readonly property var journalRow: ({ name: "00000.havnejournal", ecu: "0x7E8", ecuName: "Engine", utc: 1700000000,
                                         vinKnown: true, vinKey: "ka", fingerprint: "ab", sectors: 8, sectorsWritten: 3,
                                         nothingErased: false, restore: false, attempts: 0 })

    function journalPage(w, rows) {
        const page = createPage(w, 800)
        page.vehicles = { salt: "s", list: [{ id: "a", label: "Bench car", vinKey: "ka" }] }
        page.journals = rows
        page.storePlugins = [{ fingerprint: "ab", name: "Engine plugin" }]
        waitForPolish(find(page, "homeColumn"))
        return page
    }

    function test_unfinishedFlashesShowWithNoCarAndEachHasItsRecover() {
        verify(!Bridge.connected)
        const none = journalPage(380, [])
        verify(!find(none, "homeJournals").visible, "no journal, no list")
        const other = Object.assign({}, journalRow, { name: "1.havnejournal", vinKnown: false, vinKey: "", fingerprint: "zz" })
        const page = journalPage(380, [journalRow, other])
        verify(find(page, "homeJournals").visible)
        compare(find(page, "homeJournalsTitle").text, "Flashes that didn't finish")
        compare(find(page, "homeJournalCar_0").text, "Bench car")
        compare(find(page, "homeJournalCar_1").text, "A car whose VIN wasn't recorded")
        const detail = find(page, "homeJournalDetail_0").text
        verify(detail.indexOf("Engine plugin") >= 0, detail)
        verify(detail.indexOf("Engine (ECU 0x7E8)") >= 0, detail)
        verify(detail.indexOf("3 of 8 sectors written") >= 0, detail)
        verify(detail.indexOf("2023-11-1") >= 0, detail)
        verify(find(page, "homeJournalDetail_1").text.indexOf("A plugin that isn't installed") >= 0)
        verify(find(page, "homeJournalsHint").visible, "no car: connect first")
        compare(find(page, "homeRecover_0").text, "Recover")
        compare(find(page, "homeRecover_1").text, "Recover")
        const spy = createTemporaryObject(spyComponent, testCase, { target: page, signalName: "recoverRequested" })
        find(page, "homeRecover_1").clicked()
        compare(spy.count, 1)
        compare(spy.signalArguments[0][0].name, "1.havnejournal")
        waitForPolish(find(page, "homeColumn"))
        compare(pastTheEdge(page, page, []).join("; "), "", "nothing past the page's right edge")
        page.journals = [journalRow]
        compare(find(page, "homeJournalsTitle").text, "A flash didn't finish")
    }

    function test_recoverFollowsCanOperateWhileConnected() {
        const page = journalPage(380, [journalRow])
        const btn = find(page, "homeRecover_0")
        verify(!Bridge.connected)
        page.canRecover = false
        verify(btn.enabled, "no car: Recover opens the connect page")
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => Bridge.connected, 5000)
        verify(!btn.enabled, "connected but Diagnostics can't operate")
        page.canRecover = true
        verify(btn.enabled)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting && !Bridge.connected, 5000, "no session")
    }

    Component {
        id: spyComponent
        SignalSpy {}
    }

    function test_uprightEverythingFitsTheWidth() {
        Theme.developerMode = true
        const page = createPage(380, 800)
        page.recents = ["elm327://bt:00:11:22:33:44:55?profile=obd2"]
        page.adapters = someAdapters
        const column = find(page, "homeColumn")
        waitForPolish(column)
        compare(pastTheEdge(page, page, []).join("; "), "",
                "nothing past the page's right edge")
    }

}
