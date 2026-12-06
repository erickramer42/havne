
import QtCore
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    property alias pageComponent: pageComponent

    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }

    when: windowShown

    Component {
        id: pageComponent
        LiveViewPage { width: 900; height: 1000 }
    }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
    }

    property var grownFrom: null

    function cleanup() {
        if (grownFrom) {
            testCase.parent.Window.window.width = grownFrom[0]
            testCase.parent.Window.window.height = grownFrom[1]
            grownFrom = null
        }
        Bridge.unitSystem = 0
        Bridge.liveSignalModel.filter.clear()
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[]}')
        Harness.clearFakeKnobs()
        for (const p of Bridge.plugins())     // the store starts empty
            Bridge.removePlugin(p.sha256)
        Theme.night = "off"
        Theme.nightStyle = "amber"
        Theme.look = "dark"
    }

    function sameColor(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }

    function connectMock(page) {
        compare(Bridge.connectSession("mock://demo"), "", "mock://demo connects")
        const list = findChild(page, "signalList")
        verify(list.count > 0, "the mock set decodes signals")
        tryVerify(() => list.itemAtIndex(list.count - 1) !== null, 2000, "every row has a delegate")
        return list
    }
}
