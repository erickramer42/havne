
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "LinkHealth"
    when: windowShown

    Component { id: mainComponent; Main {} }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
    }

    function cleanup() {
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Harness.clearFakeKnobs()
    }

    function sameColor(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }

    function connect(uri) {
        compare(Bridge.connectSession(uri), "", uri + " connects")
    }

    function requireFake() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
    }

    function fakeUri(query) {
        return "j2534://" + Harness.fakeDllPath + query
    }

    function createMain() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        return main
    }

    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }

    function showPage(main, name) {
        const page = find(main.contentItem, name)
        main.gotoPage(Array.from(page.parent.children).indexOf(page))
        verify(page.visible, name + " is on screen")
        return page
    }

    function activityLog(main) {
        return find(find(main.contentItem, "logPage"), "activityLog").text
    }

    function checkSurfaces(main, state, banner) {
        compare(Bridge.linkState, state)
        const tone = Theme.linkColor(state)
        const label = Theme.linkLabel(state)
        const uri = Bridge.currentUri
        const shown = Bridge.uriLabel
        if (uri.startsWith("j2534://") && uri.includes("/"))
            verify(shown.startsWith("j2534://…/fake_j2534.dll"), "label cuts the path: " + shown)
        else
            compare(shown, uri, "label is the URI")

        sameColor(find(main.contentItem, "linkPill").tone, tone, "header pill")
        const roomy = find(main.contentItem, "headerTitle").visible
        compare(find(main.contentItem, "linkPillText").text,
                !roomy || main.isCompact ? main.shortStatusWord(Bridge.linkState) : label,
                "header pill")
        const address = find(main.contentItem, "linkPillAddress")
        compare(address.visible, Bridge.connected, "header pill's address")
        if (Bridge.connected)
            compare(address.text, "· " + SessionLabel.address(shown), "header pill's address")

        const home = showPage(main, "homePage")
        compare(find(home, "homeSession").visible, Bridge.connected, "Home's session card")
        if (Bridge.connected) {
            sameColor(find(home, "linkDot").color, tone, "Home dot")
            compare(find(home, "linkLabel").text, label, "Home label")
        }

        const dashboard = showPage(main, "dashboardPage")
        sameColor(find(dashboard, "linkDot").color, tone, "Dashboard dot")
        const dashboardLabel = find(dashboard, "linkLabel")
        compare(dashboardLabel.text,
                state === "ok" ? (dashboardLabel.roomForAddress ? "Live · " + SessionLabel.address(shown) : "Live") : label,
                "Dashboard label")
        sameColor(dashboardLabel.color, tone, "Dashboard label")

        const live = showPage(main, "livePage")
        compare(find(live, "linkBanner").visible, banner !== "", "LiveView banner shown")
        if (banner !== "") {
            const text = find(live, "linkBannerText")
            compare(text.text, banner, "LiveView banner")
            sameColor(text.color, tone, "LiveView banner")
        }

        const settings = showPage(main, "settingsPage")
        const status = find(settings, "sessionStatus")
        compare(status.text, Bridge.connected ? "Connected: " + uri : "No session",
                "Settings status")
        sameColor(status.color, tone, "Settings status")
    }

    function test_disconnected() {
        const main = createMain()
        checkSurfaces(main, "disconnected", "")
        connect("mock://demo")
        checkSurfaces(main, "ok", "")
        wait(300)   // a few health polls: a healthy mock session stays ok
        checkSurfaces(main, "ok", "")
    }

    function test_aReadThatFailsIsQuietOrAFault_data() {
        return [{ tag: "quiet", status: "9", episodes: false,   // ERR_TIMEOUT
                  banner: "Vehicle not responding: quiet bus; check the ignition",
                  log: "Link: vehicle not responding" },
                { tag: "fault", status: "7", episodes: true,   // ERR_FAILED
                  banner: "Adapter fault: 1 episode, retrying with backoff",
                  log: "Link: adapter fault (1 episode(s))" }]
    }
    function test_aReadThatFailsIsQuietOrAFault(data) {
        requireFake()
        Harness.armFakeKnob("ECUIO_FAKE_READ_STATUS", data.status)
        const main = createMain()
        connect(fakeUri("?profile=raw&filter=0x7E8"))
        tryCompare(Bridge, "linkState", data.tag, 5000)
        if (data.episodes)
            compare(Bridge.errorEpisodes, 1, "one episode while the failure lasts")
        checkSurfaces(main, data.tag, data.banner)
        verify(activityLog(main).includes(data.log), data.tag + " log line")
    }

    function test_requests() {
        requireFake()
        Harness.armFakeKnob("ECUIO_FAKE_WRITE_STATUS", "7")   // ERR_FAILED
        Harness.armFakeKnob("ECUIO_FAKE_WRITE_STATUS_FROM", "2")
        const main = createMain()
        connect(fakeUri(""))
        tryCompare(Bridge, "linkState", "requests", 5000)
        checkSurfaces(main, "requests", "Requests failing: check the vehicle connection and ignition")
        verify(activityLog(main).includes("Link: requests failing (1 episode(s))"),
               "requests log line")
    }

    function test_disconnectClearsTheLastState() {
        requireFake()
        Harness.armFakeKnob("ECUIO_FAKE_READ_STATUS", "7")
        const main = createMain()
        connect(fakeUri("?profile=raw&filter=0x7E8"))
        tryCompare(Bridge, "linkState", "fault", 5000)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        checkSurfaces(main, "disconnected", "")
    }
}
