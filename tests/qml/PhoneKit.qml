
import QtCore
import QtQuick
import QtQuick.Controls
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

    property var keptMain: null
    property var newWindow: null

    Settings {
        id: uiStore
        category: "ui"
        property bool menuWide: false
    }
    Settings {
        id: recordingStore
        category: "recordings"
    }
    Settings {
        id: vehicleStore
        category: "vehicles"
        property string book: ""
    }

    function storeSpanHintSeen(on) {
        recordingStore.setValue("spanHintSeen", on)
        recordingStore.sync()
    }

    function freshMain() {
        dropKept()
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        return main
    }

    function dropKept() {
        if (keptMain) {
            keptMain.destroy()
            keptMain = null
        }
    }

    function loadMain() {
        let main = keptMain
        if (main) {
            asNew(main)
        } else {
            main = mainComponent.createObject(testCase)
            verify(main, "Main loads")
            keptMain = main
            newWindow = { width: main.width, height: main.height, pointSize: main.font.pointSize,
                          pixelSize: main.font.pixelSize }
        }
        return main
    }

    // trap: a kept window has to read back everything a new one reads when it is made
    function asNew(main) {
        const dash = find(main.contentItem, "dashboardPage")
        const settings = find(main.contentItem, "settingsPage")
        const recordings = find(main.contentItem, "recordingsPage")
        const log = find(main.contentItem, "logPage")
        const live = find(main.contentItem, "livePage")
        find(main.contentItem, "zoomRoot").forceActiveFocus()
        dash.stopEditing()
        dash.closePanel()
        dash.phoneEdit = false
        dash.form = Qt.binding(() => Theme.mobile || dash.phoneEdit ? "phone" : "desktop")
        dash.setupOffer = Qt.binding(() => settings.setupPart.offer)
        dash.doc = Qt.binding(() => dash.parsed.doc)
        dash.addKind = ""
        dash.changingKind = false
        dash.copied = null
        dash.alertNote = ""
        dash.connectTapped = ""
        dash.historyPart.clearHistory()
        dash.historyPart.lastAt = 0
        dash.addFlowPart.profileRows = []
        dash.addFlowPart.rowsFor = ""
        dash.addFlowPart.guessed = null
        const drive = dash.drivePart
        drive.leaveDrive(false)
        drive.barsUp = false
        drive.barsHeld = false
        drive.driveHintUp = false
        drive.driveLogEnded = false
        drive.barTouches = 0
        dash.goTo(0)
        if (recordings.viewing)
            recordings.openPart.backToList()
        recordingStore.sync()
        recordings.chartHeight = Number(recordingStore.value("chartHeight", -1))
        recordings.stripFolded = String(recordingStore.value("stripFolded", false)) === "true"
        recordings.importOpen = false
        recordings.importFile = ""
        recordings.importMap = ""
        recordings.importNote = ""
        recordings.importFailed = false
        live.maximizedTall = false
        live.maximizedShort = true
        recordings.maximizedTall = false
        recordings.maximizedShort = true
        live.snapshot = null
        live.snapshotEndMs = 0
        live.snapshotStartMs = 0
        live.viewEndMs = 0
        live.cursorMs = NaN
        live.pausedAt = 0
        settings.closeShown()
        settings.pageKey = ""
        settings.backLeaves = false
        sessionStore.sync()
        vehicleStore.sync()
        settings.vehicles = VehicleBook.parse(String(vehicleStore.value("book", "")))
        const migrated = VehicleBook.migrate(settings.vehicles)
        if (migrated.doc !== settings.vehicles)
            settings.saveVehicles(migrated.doc)
        const from = settings.connectFromPart
        const uri = from.keptUri(String(sessionStore.value("uri", ""))) ? String(sessionStore.value("uri", "")) : ""
        settings.connectPart.uriField.text = ""
        settings.uriPart.profileChoice = "default"
        settings.connectPart.uriField.text = from.listConnectUri(uri)
        from.recentUris = from.parseRecentUris(String(sessionStore.value("recentUris", "[]")), uri)
        from.connectKeeps = ""
        settings.bluetoothAdapters = Qt.binding(() => Bluetooth.adapters)
        settings.refreshDevices()
        settings.devicesOtherOpen = false
        settings.confirming = ""
        settings.plottedApplied = false
        settings.lastActivity = "Ready."
        settings.connectPart.errorLabel.text = ""
        settings.connectPart.errorLabel.visible = false
        settings.connectPart.logExplains = false
        settings.autoPending = false
        settings.connectLastOffer = false
        settings.bluetoothAsks = 0
        settings.bluetoothRechecks = 0
        recordings.cursorMs = NaN
        recordings.cursorBMs = NaN
        recordings.spanHintUp = false
        recordings.spanHintSeen = String(recordingStore.value("spanHintSeen", false)) === "true"
        recordings.viewT0 = 0
        recordings.viewT1 = 1000
        recordings.plotted = ({})
        recordings.slots = ({})
        recordings.rowsPerSecond = 0
        recordings.stretchUnits = 0
        log.view = "activity"
        log.byId = false
        log.filterOpen = false
        log.exportNote = ""
        log.exportFailed = false
        scrolledBack(main.contentItem)
        main.menuOpen = false
        uiStore.sync()
        main.menuWide = String(uiStore.value("menuWide", false)) === "true"
        main.writeAsked = ""
        main.replayPending = ""
        main.reviewScreen = ({})
        main.reviewSha = ""
        main.testMobile = false
        main.driveMobile = false
        main.testInsets = ({ left: 0, top: 0, right: 0, bottom: 0 })
        main.testWindowSafe = ({ left: 0, top: 0, right: 0, bottom: 0 })
        main.width = newWindow.width
        main.height = newWindow.height
        if (newWindow.pixelSize > 0)
            main.font.pixelSize = newWindow.pixelSize
        else
            main.font.pointSize = newWindow.pointSize
        main.gotoPage(main.homePage)
        main.cameFrom = -1
        main.lastPage = 0
        main.cameFromBeforeLog = -1
    }

    function scrolledBack(item) {
        for (const child of item.children) {
            if (child.contentY !== undefined && child.originY !== undefined) {
                child.contentX = child.originX
                child.contentY = child.originY
            }
            scrolledBack(child)
        }
    }

    readonly property var pageNames: ["homePage", "dashboardPage", "livePage", "diagnosticsPage", "logPage",
                                      "recordingsPage", "settingsPage"]
    readonly property var ownTree: ["objectName", "data", "children", "visibleChildren", "resources",
                                    "contentData", "contentChildren", "focus", "activeFocus"]

    function windowState(main) {
        const state = { main: stateOf(main, 0) }
        state.overlay = Array.from(main.contentItem.Overlay.overlay.children).filter(c => c.visible)
                             .map(c => String(c).replace(/\(0x[0-9a-f]+\)/, ""))
        for (const name of pageNames)
            state[name] = stateOf(find(main.contentItem, name), 0)
        return state
    }

    function stateOf(object, depth) {
        const state = {}
        for (const key in object) {
            let value
            try {
                value = object[key]
            } catch (e) {
                continue
            }
            if (typeof value === "function" || key.endsWith("Changed") || ownTree.indexOf(key) >= 0)
                continue
            if (value !== null && typeof value === "object" && value.objectName !== undefined) {
                if (key.endsWith("Part") && depth < 1)
                    state[key] = stateOf(value, depth + 1)
                continue
            }
            state[key] = value
        }
        return state
    }

    function sorted(key, value) {
        if (value === null || typeof value !== "object" || Array.isArray(value))
            return value
        const out = {}
        for (const k of Object.keys(value).sort())
            out[k] = value[k]
        return out
    }

    function text(value) {
        try {
            return String(JSON.stringify(value, sorted))
        } catch (e) {
            return String(value)
        }
    }

    readonly property var layoutCountersAndClocks: /(^|\.)(childrenRect|transformOriginPoint|implicit\w+|available\w+|nowMs|vinRev|storeRev|framesThisSecond|framesPerSecond|activeFocusItem|paneBoxes|labelBoxes|listPaneWidth)$|(Part|Page)\.(x|y|width|height|contentWidth|contentHeight|defaultChartHeight)$/

    function differences(a, b, path) {
        const found = []
        for (const key in a) {
            const here = path + key
            const nested = typeof a[key] === "object" && a[key] !== null && !Array.isArray(a[key])
                           && typeof b[key] === "object" && b[key] !== null
                           && key !== "overlay" && (key.endsWith("Part") || key.endsWith("Page") || key === "main")
            if (nested)
                found.push(...differences(a[key], b[key], here + "."))
            else if (!layoutCountersAndClocks.test(here) && text(a[key]) !== text(b[key]))
                found.push(here)
        }
        return found
    }

    function mainAt(width, height, fresh) {
        const main = fresh ? freshMain() : loadMain()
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

    function phoneMain(fresh) {
        const main = fresh ? freshMain() : loadMain()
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
