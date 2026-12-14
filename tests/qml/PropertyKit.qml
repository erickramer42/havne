import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: kit
    when: windowShown

    Component { id: mainComponent; Main {} }

    property var main: null
    property var before: ({})
    property int cameFrom: -1
    property string action: ""
    property bool overran: false
    readonly property int boundMs: 10000
    readonly property var pageNames: ["homePage", "dashboardPage", "livePage", "diagnosticsPage",
                                      "logPage", "recordingsPage", "settingsPage"]

    function init() {
        failOnWarning(new RegExp("^qrc:/qt/qml/App/"))
    }
    function cleanup() {
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Harness.clearFakeKnobs()
        main = null
    }

    function item(name) {
        return findChild(main.contentItem, name)
    }
    function navButtons() {
        const found = []
        const visit = node => {
            for (const c of node.children) {
                if (c.active !== undefined && c.label !== undefined && c.modelData !== undefined)
                    found.push(c)
                else
                    visit(c)
            }
        }
        visit(main.contentItem)
        return found
    }
    function fakeUri(query) {
        return "j2534://" + Harness.fakeDllPath + query
    }
    function settle(done) {
        const start = Date.now()
        while (!done() && Date.now() - start < boundMs)
            wait(20)
        overran = !done()
    }
    function idle() {
        return !Bridge.connected && !Bridge.connecting && !Bridge.disconnecting
    }

    readonly property var alphabet: [
        { feature: "Connect", control: "connectButton", pre: idle,
          act: uri => {
              item("uriField").text = uri
              item("connectButton").clicked()
              settle(() => !Bridge.connecting && (Bridge.connected || item("errorLabel").text !== ""))
          } },
        { feature: "Disconnect", control: "disconnectButton", pre: () => Bridge.connected,
          act: () => {
              item("disconnectButton").clicked()
              settle(idle)
          } },
        { feature: "Disconnect", control: "homeDisconnect", pre: () => Bridge.connected,
          act: () => {
              item("homeDisconnect").clicked()
              settle(idle)
          } },
        { feature: "Nav btn", control: "navBtn", pre: () => !main.isCompact,
          act: page => navButtons()[page].clicked() },
        { feature: "Tab bar page", control: "tab_*", pre: () => main.isCompact,
          act: page => item("tab_" + page).clicked() },
        { feature: "Back key", control: "", pre: () => true, act: () => main.goBack() },
        { feature: "Keep awake", control: "keepAwakeBox", pre: () => true,
          act: () => item("keepAwakeBox").toggle() },
        { feature: "Developer mode", control: "developerBox", pre: () => true,
          act: () => item("developerBox").toggle() },
        { feature: "fake: reads fail", control: "", pre: idle,
          act: status => Harness.armFakeKnob("ECUIO_FAKE_READ_STATUS", status) },
        { feature: "fake: the link turns", control: "", pre: () => Bridge.connected,
          act: () => settle(() => Bridge.linkState !== "ok") }
    ]

    function pagesReachableAndBack() {
        const shown = pageNames.filter(n => item(n).visible)
        if (shown.length !== 1 || shown[0] !== pageNames[main.currentPage])
            return "shown " + shown + " on page " + main.currentPage
        const ways = navButtons()
        if (!main.isCompact && (ways.length !== pageNames.length || ways.some(b => !b.visible || !b.enabled)))
            return "a page has no way in"
        if (action !== "Back key")
            return ""
        if (before.page === main.logPage && before.cameFrom >= 0 && main.currentPage !== before.cameFrom)
            return "back from the log went to " + main.currentPage + ", not " + before.cameFrom
        return ""
    }
    function noStaleLinkBanner() {
        if (Bridge.connected || Bridge.connecting)
            return ""
        if (Bridge.linkState !== "disconnected")
            return "the link reads " + Bridge.linkState
        if (item("linkPillAddress").visible)
            return "the header still names an address"
        if (!Qt.colorEqual(item("linkPill").tone, Theme.linkColor("disconnected")))
            return "the header pill keeps the last tone"
        if (findChild(item("livePage"), "linkBanner").visible)
            return "Live keeps its banner"
        return ""
    }
    function connectAndDisconnectEnd() {
        return overran && ["Connect", "Disconnect"].includes(action) ? "didn't end within " + boundMs + " ms" : ""
    }
    readonly property var invariants: [
        { name: "pagesReachableAndBack", check: pagesReachableAndBack },
        { name: "noStaleLinkBanner", check: noStaleLinkBanner },
        { name: "connectAndDisconnectEnd", check: connectAndDisconnectEnd }
    ]

    function step(n, key, arg) {
        const a = alphabet.find(r => (r.control || r.feature) === key)
        if (!a || !a.pre())
            return ["step " + n + " " + key + ": precondition unmet"]
        before = { page: main.currentPage, cameFrom: cameFrom }
        action = a.feature
        overran = false
        a.act(arg)
        wait(50)
        if (main.currentPage !== before.page)
            cameFrom = before.page
        return invariants.map(i => {
            const words = i.check()
            return words === "" ? "" : "step " + n + " " + key + ": " + i.name + ": " + words
        }).filter(line => line !== "")
    }
    function walk(steps) {
        main = createTemporaryObject(mainComponent, kit)
        cameFrom = -1
        verify(main, "Main loads")
        let out = []
        for (let n = 0; n < steps.length && out.length === 0; ++n)
            out = step(n, steps[n][0], steps[n][1])
        return out.join("\n")
    }
}
