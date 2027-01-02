
import QtCore
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    when: windowShown
    property alias mainComponent: mainComponent

    Component { id: mainComponent; Main {} }
    Settings {
        id: sessionStore
        category: "session"
    }

    function init() {
        sessionStore.setValue("setupOffered", true)
        sessionStore.sync()
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        Theme.developerMode = false
    }

    property var driveMobileMain: null
    function cleanup() {
        if (driveMobileMain !== null)
            driveMobileMain.driveMobile = false
        driveMobileMain = null
        Theme.driveMobile = false
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[{"key":"c","name":"C",'
                              + '"when":{"signal":["id:1001"],"unit":"RPM","above":90000},"mark":true}]}')
        Relay.stop()
        Theme.developerMode = false
        Theme.night = "off"
        Theme.nightStyle = "amber"
        Theme.look = "dark"
        Theme.zoom = 1.0
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Bridge.recording = false
        Bridge.minSweepMs = 0
    }

    function grouped(n) { return Number(n).toLocaleString(Qt.locale(), 'f', 0) }

    function stackIndex(page) {
        const item = page.parent.objectName === "dashFrame" ? page.parent : page
        return Array.from(item.parent.children).indexOf(item)
    }
    function openLive(main) {
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        const live = find(main.contentItem, "livePage")
        main.gotoPage(stackIndex(live))
        return live
    }
    function loadMain() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        return main
    }
    function mainAt(width, height) {
        const main = loadMain()
        main.width = width
        main.height = height
        return main
    }
    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }
    function openFindings(width, profile, height) {
        const main = mainAt(width, height || 832)
        main.font.pixelSize = 16
        const page = find(main.contentItem, "recordingsPage")
        main.gotoPage(stackIndex(page))
        page.openPart.open({ title: "Findings", uri: "replay://x?profile=" + profile, source: "",
                    folder: Harness.recordingFixtures + "/findings", profile: profile })
        const chart = find(page, "chartFrame")
        tryVerify(() => chart.visible, 10000, "the recording opens")
        verify(waitForPolish(main), "laid out")
        return { main, page, chart }
    }

    function label(item) {
        if (item.objectName || item.text)
            return item.objectName || item.text
        let up = item.parent
        while (up && !up.objectName)
            up = up.parent
        return String(item).replace(/\(0x[0-9a-f]+\)/, "") + " in " + (up ? up.objectName : "?")
    }

    function pastTheEdge(item, edge, out) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible || child.width <= 0)
                continue
            if (/^QQuickItem(_QML_\d+)?\(/.test(String(child)) && child.rotation !== 0) {
                pastTheEdge(child, edge, out)
                continue
            }
            if (child.rotation !== 0) {
                const mid = child.mapToItem(edge, child.width / 2, child.height / 2).x
                const right = mid + Math.hypot(child.width, child.height) / 2
                if (right > edge.width + 0.5)
                    out.push(label(child) + " at " + Math.round(right))
                continue
            }
            const painted = child.elide !== undefined && !child.clip
                            ? Math.max(child.width, child.contentWidth) : child.width
            const right = child.mapToItem(edge, painted, 0).x
            if (right > edge.width + 0.5)
                out.push(label(child) + " at " + Math.round(right))
            pastTheEdge(child, edge, out)
        }
        return out
    }

    readonly property string guessFile:
        "Time since the logger started,Engine speed measured at the crankshaft position sensor [rpm],"
        + "Intake air temperature after the intercooler (deg C),Always empty\n"
        + "0,800.5,31.5,\n1,900.25,31.75,\n2,950,32,\n"

    function uprightViewer(row) {
        const main = mainAt(384, 832)
        main.font.pixelSize = 16
        const page = find(main.contentItem, "recordingsPage")
        main.gotoPage(stackIndex(page))
        page.chartHeight = -1
        page.openPart.open(row)
        tryVerify(() => find(page, "signalRows").visible && find(page, "signalRows").itemAtIndex(0) !== null,
                  10000, "the recording opens")
        verify(waitForPolish(main), "laid out")
        return { main: main, page: page }
    }

    function onGlass(item, main) {
        return item.mapToItem(main.contentItem, 0, 0, item.width, item.height)
    }

    function tap(item, x, y) {
        const seq = touchEvent(item)
        seq.press(0, item, x, y).commit()
        seq.release(0, item, x, y).commit()
    }

    function phoneMain() {
        const main = loadMain()
        main.testMobile = true
        main.width = 384
        main.height = 832
        main.font.pixelSize = 16
        verify(waitForPolish(main), "laid out")
        return main
    }

    // trap: the list's first refresh runs from Qt.callLater and lists this machine's adapters: wait for it before setting the devices
    function dashConnectListOn(main, recents, bluetooth) {
        const dash = find(main.contentItem, "dashboardPage")
        const settings = find(main.contentItem, "settingsPage")
        let refreshed = false
        const onShown = () => refreshed = true
        dash.connectListShown.connect(onShown)
        try {
            dash.form = "phone"
            settings.connectFromPart.recentUris = recents
            main.gotoPage(main.dashboardPage)
            tryVerify(() => findChild(dash, "dashConnectList") !== null, 3000, "the list loads")
            tryVerify(() => refreshed, 2000, "its first refresh, before the devices below")
        } finally {
            dash.connectListShown.disconnect(onShown)
        }
        settings.j2534Devices = []
        settings.serialPorts = []
        settings.canInterfaces = []
        settings.bluetoothAdapters = bluetooth || []
        verify(waitForPolish(main), "laid out")
        return findChild(dash, "dashConnectList")
    }
}
