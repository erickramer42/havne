
import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    when: windowShown
    width: 1280
    height: 800

    property alias storeComponent: storeComponent

    Component { id: pageComponent; DashboardPage { width: 1280; height: 800 } }
    Component {
        id: storeComponent
        Settings {
            category: "dashboards"
            property string phone: ""
            property string desktop: ""
            property int phonePage: 0
            property int desktopPage: 0
            property string phoneUnread: ""
            property string desktopUnread: ""
        }
    }

    function init() {
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting && !Bridge.connected, 5000, "no session at the start")
        wait(0)
        const store = createTemporaryObject(storeComponent, testCase)
        for (const key of ["phone", "desktop", "phoneUnread", "desktopUnread"])
            store.setValue(key, "")
        store.setValue("phonePage", 0)
        store.setValue("desktopPage", 0)
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        failOnWarning(/^Model size of /)
        keptTaken = ({})
    }

    function cleanup() {
        for (const key in keptPages)
            park(key)
        DocumentPicker.setPickerForTesting(false)
        Theme.night = "off"
        Theme.look = "dark"
        Bridge.unitSystem = 0
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        for (const p of Bridge.plugins())     // the store starts empty
            Bridge.removePlugin(p.sha256)
    }

    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }

    property var ownKept: ({})
    readonly property var keptPages: parent && parent.keptPages ? parent.keptPages : ownKept
    property var keptTaken: ({})

    function alive(page) {
        try {
            return !!page && page.width !== undefined
        } catch (e) {
            return false
        }
    }

    function park(key) {
        const page = keptPages[key]
        if (!alive(page)) {
            delete keptPages[key]
            return
        }
        for (let up = page.Window.activeFocusItem; up; up = up.parent) {
            if (up === page) {
                page.destroy()
                delete keptPages[key]
                return
            }
        }
        page.stopEditing()
        page.drivePart.leaveDrive(false)
        page.goTo(0)
        const swipe = find(page, "dashPages")
        // trap: a kept page's swipe once sat on "1 of 1"; the cause isn't found, so put it at 0
        if (swipe.count === page.pages.length && swipe.currentIndex !== page.pageIndex)
            swipe.setCurrentIndex(page.pageIndex)
        const view = swipe.contentItem
        view.cancelFlick()
        view.contentX = 0
        page.visible = false
        page.doc = { pages: [] }
    }

    function asNew(page, props, doc) {
        const focused = page.Window.activeFocusItem
        if (focused && focused !== page.Window.window.contentItem)
            focused.focus = false
        page.stopEditing()
        page.closePanel()
        const drive = page.drivePart
        drive.leaveDrive(false)
        drive.barsUp = false
        drive.barsHeld = false
        drive.driveHintUp = false
        drive.driveLogEnded = false
        drive.barTouches = 0
        drive.driveHideMs = 4000
        drive.driveOrientation = "follow"
        drive.driveTabBarHeight = 0
        drive.driveInsetTop = 0
        drive.driveInsetBottom = 0
        drive.driveLogTime = ""
        drive.driveLogSize = ""
        page.historyPart.clearHistory()
        page.historyPart.undoLineMs = 5000
        page.historyPart.lastAt = 0
        page.addFlowPart.profileRows = []
        page.addFlowPart.rowsFor = ""
        page.addFlowPart.guessed = null
        page.editsPart.pluginPageList = []
        page.layoutFilePart.noteLayout("")
        page.vehicles = VehicleBook.empty()
        page.offlineUri = ""
        page.pickedSets = []
        page.profileNames = ({})
        page.problemDismissed = false
        page.changingKind = false
        page.addKind = ""
        page.fileAdds = false
        page.copied = null
        page.alertNote = ""
        page.sideCellMinWidth = 140
        page.sweepMs = 1550
        page.connectUris = []
        page.connectVehicleUri = ""
        page.connectAdapters = []
        page.connectProfileWords = ({})
        page.connectTapped = ""
        page.width = 1280
        page.height = 800

        const disk = createTemporaryObject(storeComponent, testCase)
        const store = find(page, "dashStore")
        page.restored = false
        for (const key of ["phone", "desktop", "phoneUnread", "desktopUnread"])
            store[key] = String(disk.value(key, ""))
        store.phonePage = Number(disk.value("phonePage", 0))
        store.desktopPage = Number(disk.value("desktopPage", 0))
        store.phoneDrive = String(disk.value("phoneDrive", false)) === "true"
        store.driveHints = Number(disk.value("driveHints", 0))
        page.visible = true
        page.doc = doc
        for (const key in props)
            page[key] = props[key]
        page.pageIndex = 0
        page.goTo(page.form === "phone" ? store.phonePage : store.desktopPage)
        page.restored = true
        page.sweptThisSession = false
        page.sweptAt = 0
        page.maybeSweep()
    }

    function freshPage(doc) {
        const fresh = createTemporaryObject(pageComponent, testCase.Window.window.contentItem, {})
        fresh.doc = doc
        return fresh
    }

    readonly property var ownTree: ["objectName", "data", "children", "visibleChildren", "resources",
                                    "contentData", "contentChildren", "focus", "activeFocus"]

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

    function text(value) {
        try {
            return JSON.stringify(value)
        } catch (e) {
            return String(value)
        }
    }

    function differences(a, b, path) {
        const found = []
        for (const key in a) {
            const here = path + key
            if (typeof a[key] === "object" && a[key] !== null && !Array.isArray(a[key])
                    && key.endsWith("Part")) {
                found.push(...differences(a[key], b[key], here + "."))
            } else if (text(a[key]) !== text(b[key])) {
                found.push(here)
            }
        }
        return found
    }

    function keptKey(props, doc) {
        if (!doc)
            return ""
        for (const key in props) {
            if (["form", "width", "height", "vehicles"].indexOf(key) < 0)
                return ""
        }
        if (props.form === undefined)
            return "desktop"
        return props.form === "phone" ? "phone" : ""
    }

    function pageOf(props, doc) {
        const key = keptKey(props, doc)
        if (key === "" || keptTaken[key]) {
            const fresh = createTemporaryObject(pageComponent, testCase.Window.window.contentItem, props)
            if (doc)
                fresh.doc = doc
            return fresh
        }
        keptTaken[key] = true
        if (!alive(keptPages[key])) {
            const start = key === "phone" ? { form: "phone" } : {}
            keptPages[key] = pageComponent.createObject(testCase.Window.window.contentItem, start)
            verify(keptPages[key], "the page loads")
        }
        const page = keptPages[key]
        asNew(page, props, doc)
        return page
    }

    function storedPageOf(props, doc) {
        const page = pageOf(props, doc)
        find(page, "dashStore")[page.form === "phone" ? "phone" : "desktop"] = DashboardBook.serialize(doc)
        return page
    }

    function editing(page) {
        page.startEditing()
        return page
    }
    function selected(page) {
        page.startEditing()
        press(find(page, "dashCell_0_0"))
        return page
    }

    function chooseKind(page, kind) {
        click(page, "dashAdd")
        click(page, "addKind_" + kind)
    }

    function docOf(cells) {
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: cells }]
        return d
    }
    function cellOf(label, kind) {
        return { kind: kind || "digital", w: 2, h: 4, label: label, refs: ["id:1001"],
                 unit: "RPM", options: { from: 0, to: 8000 } }
    }
    function labels(page) {
        return page.doc.pages[page.pageIndex].cells.map(c => c.label)
    }
    function storedText(page) {
        return find(page, "dashStore")[page.form === "phone" ? "phone" : "desktop"]
    }
    function click(page, name) {
        const item = find(page, name)
        verify(item.visible && item.enabled, name + " can be pressed")
        press(item)
    }
    function press(item) {
        verify(waitForPolish(item.Window.window), item.objectName + " is laid out")
        for (let up = item.parent; up; up = up.parent) {
            if (up.objectName === "dashPages") {
                const view = up.contentItem
                const slid = () => view.currentItem && Math.abs(view.contentX - view.currentItem.x) < 0.5
                // trap: a kept page whose pages an earlier case deleted can leave contentX at the old page, never sliding
                for (let waited = 0; waited < 1500 && !slid(); waited += 50)
                    wait(50)
                if (!slid() && view.currentItem)
                    view.positionViewAtIndex(view.currentIndex, ListView.Beginning)
                tryVerify(slid, 3000, item.objectName + "'s page has slid in")
            }
        }
        let scrolled = null
        let was = 0
        let inSide = false
        for (let up = item.parent; up; up = up.parent) {
            if (up.objectName === "dashSidePanel" && up.visible) {
                inSide = true
                const at = item.mapToItem(up, item.width / 2, item.height / 2)
                if (at.y > up.height - 24 || at.y < 24)
                    up.contentY = Math.max(0, Math.min(up.contentHeight - up.height,
                                                       up.contentY + at.y - up.height / 2))
            }
        }
        for (let up = item.parent; up && !inSide; up = up.parent) {
            if (up.objectName.startsWith("dashPage_")) {
                const at = item.mapToItem(up, item.width / 2, item.height / 2)
                if (at.y > up.height - 24) {
                    was = up.contentY
                    up.contentY = Math.max(0, Math.min(up.contentHeight - up.height,
                                                       up.contentY + at.y - up.height / 2))
                    scrolled = up
                }
            }
        }
        let last = null
        tryVerify(() => {
            const at = item.mapToItem(null, 0, 0)
            const still = last !== null && at.x === last.x && at.y === last.y
            last = at
            return still
        }, 3000, item.objectName + " stops moving")
        mouseClick(item)
        if (scrolled)
            scrolled.contentY = was
    }
    function type(field, text) {
        field.text = text
        field.textEdited()
        field.editingFinished()
    }
    function spin(box, value) {
        box.value = value
        box.valueModified()
    }

    function hold(page, cell, platformHold) {
        tryVerify(() => cell.width > 0, 3000, "laid out")
        verify(waitForPolish(page.Window.window), "laid out")
        if (!platformHold)
            shortHold(cell)
        mousePress(cell)
        tryVerify(() => page.held >= 0, 10000, "the hold completes")
    }

    readonly property int shortHoldMs: 200
    function shortHold(cell) {
        find(cell, "cellTap").pressAndHoldInterval = shortHoldMs
    }

    function layoutUrl(name) {
        return Harness.writeScratchFile(name, "")
    }

    function twoPages() {
        const d = docOf([cellOf("A"), cellOf("B"),
                         { kind: "bar", w: 2, h: 2, label: "C", refs: ["id:1001"], unit: "RPM",
                           options: { from: 0, to: 8000 } },
                         { kind: "digital", w: 1, h: 20, label: "T", refs: ["id:1001"], unit: "RPM",
                           options: { from: 0, to: 8000 } }])
        d.pages[0].name = "One"
        d.pages.push({ name: "Two", cells: [cellOf("D")] })
        return d
    }
}
