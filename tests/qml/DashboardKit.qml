
import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    property alias hubComponent: hubComponent
    property alias pageComponent: pageComponent
    property alias storeComponent: storeComponent

    when: windowShown

    Component { id: hubComponent; SignalHub {} }

    Component { id: pageComponent; DashboardPage { width: 1280; height: 800 } }

    Component {
        id: storeComponent
        Settings {
            category: "dashboards"
            property string phone: ""
            property string desktop: ""
            property int phonePage: 0
            property int desktopPage: 0
        }
    }

    readonly property var gaugeSignals: ({
        "Engine speed": ["rpm", "RPM"],
        "Vehicle speed": ["speed", "Vehicle Speed"],
        "Coolant": ["coolant", "Coolant Temp"],
        "Oil temp": ["oil", "Engine Oil Temp"],
        "Boost": ["boost", "Boost"],
        "IAT": ["iat", "Intake Air Temp"],
        "MAF": ["maf", "MAF"],
        "Lambda": ["lambda", "Lambda"],
        "Battery": ["battery", "Battery Voltage"]
    })

    function refsOf(label) {
        return Bridge.gaugeSignals[gaugeSignals[label][0]]
    }

    function init() {
        wait(0)
        const store = createTemporaryObject(storeComponent, testCase)
        store.setValue("phone", "")
        store.setValue("desktop", "")
        store.setValue("phonePage", 0)
        store.setValue("desktopPage", 0)
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        failOnWarning(/^Model size of /)   // a Repeater handed a negative count
    }

    function cleanup() {
        Theme.night = "off"
        Theme.nightStyle = "amber"
        Theme.look = "dark"
        Theme.nightFrom = "19:00"
        Theme.nightUntil = "07:00"
        Theme.now = () => new Date()
        Theme.shortLayout = false
        Bridge.unitSystem = 0
        Bridge.pickGauges = []
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[]}')
        for (const p of Bridge.plugins())     // the store starts empty
            Bridge.removePlugin(p.sha256)
        Harness.clearFakeKnobs()
    }

    function pageOf(props, doc, inWindow) {
        const page = createTemporaryObject(pageComponent,
                                           inWindow ? testCase.Window.window.contentItem
                                                    : testCase, props)
        if (doc)
            page.doc = doc
        return page
    }

    function connect(uri) {
        compare(Harness.connectNow(uri), "", uri + " connects")
    }

    function gauges(page) {
        const found = {}
        function walk(item) {
            for (let i = 0; i < item.children.length; ++i) {
                const child = item.children[i]
                if (child.label !== undefined && child.note !== undefined
                        && child.valueText !== undefined)
                    found[child.label] = child
                walk(child)
            }
        }
        walk(page)
        for (const label in gaugeSignals)
            verify(found[label], "the Dashboard has a gauge labeled " + label)
        return found
    }

    function keptFile(text) {
        const r = Bridge.keepSignalText(text, "", "", "")
        return { ok: r.ok, words: r.words, sha256: r.sha256,
                 profile: r.ok ? r.profiles[0] : "" }
    }

    function pagesDoc(n) {
        const d = DashboardBook.builtIn("desktop")
        for (let i = 1; i < n; ++i)
            d.pages.push({ name: "Page " + (i + 1),
                           cells: JSON.parse(JSON.stringify(d.pages[0].cells)) })
        return d
    }

    function tabsDoc(n) {
        const d = pagesDoc(n)
        const one = d.pages[0].cells.filter(c => c.kind === "digital").slice(0, 1)
        verify(one.length === 1, "the built-in layout has a digital cell")
        for (const p of d.pages)
            p.cells = JSON.parse(JSON.stringify(one))
        return d
    }

    function docOf(cells) {
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: cells }]
        return d
    }

    function gaugeOf(cell) {
        return findChild(cell, "gauge").item
    }

    function loaders(page) {
        const found = []
        function walk(item) {
            for (let i = 0; i < item.children.length; ++i) {
                const child = item.children[i]
                if (child.objectName === "gauge" && child.status !== undefined)
                    found.push(child)
                walk(child)
            }
        }
        walk(page)
        return found
    }

    function allLoaded(page) {
        return loaders(page).every(l => l.status === Loader.Ready)
    }
}
