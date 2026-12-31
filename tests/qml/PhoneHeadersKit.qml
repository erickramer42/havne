
import QtCore
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneHeaders"

    function test_theHeadersLogStartsStopsAndOpensItsFolder() {
        const main = mainAt(384, 800)
        main.font.pixelSize = 16
        const start = find(main.contentItem, "startLogButton")
        const stop = find(main.contentItem, "stopLogButton")
        const readout = find(main.contentItem, "logReadout")
        const mark = find(main.contentItem, "markButton")
        const disconnect = find(main.contentItem, "disconnectButton")
        const title = find(main.contentItem, "headerTitle")
        const row = find(main.contentItem, "headerRow")
        verify(!start.visible, "nothing to log before a connect")
        compare(Harness.connectNow("mock://logged"), "", "mock://logged connects")
        tryVerify(() => start.visible && start.enabled, 5000, "Start log once connected")
        verify(!disconnect.visible && find(main.contentItem, "headerMore").visible,
               "Disconnect is in the overflow menu on a narrow bar")
        waitForRendering(main.contentItem)
        verify(!title.visible, "the name gives way to Start log on a phone")
        const pillText = find(main.contentItem, "linkPillText")
        tryCompare(pillText, "text", "Connected", 5000, "the state is a word, not 'Ses...'")
        verify(!pillText.truncated, "and it fits")
        compare(find(main.contentItem, "linkPillAddress").text, "· mock://logged")
        let out = pastTheEdge(row, main.contentItem, [])
        compare(out.length, 0, "before the log, past " + main.contentItem.width + " px: "
                               + out.join(", "))
        start.clicked()
        verify(Bridge.logActive, "the log runs")
        verify(stop.visible && readout.visible, "Stop log and the readout")
        verify(!start.visible && !mark.visible && !disconnect.visible,
               "Start log, Mark and Disconnect step aside")
        tryVerify(() => Bridge.logBytes > 0 && Bridge.logElapsedMs >= 1000, 10000,
                  "the readout's second")
        tryVerify(() => /^\d+:\d\d$/.test(readout.text), 2000, readout.text)
        verify(!find(main.contentItem, "linkPillRecording").visible, "a log is no recording")
        waitForRendering(main.contentItem)
        verify(!title.visible, "the name gives way on a phone")
        out = pastTheEdge(row, main.contentItem, [])
        compare(out.length, 0, "past " + main.contentItem.width + " px: " + out.join(", "))

        const gutter = main.width - row.width
        readout.text = "10:05:07\n123.4 MB"
        for (const [width, named] of [[420, false], [420 + gutter, true]]) {
            main.width = width
            waitForRendering(main.contentItem)
            compare(title.visible, named, "the name at " + width + " px")
            out = pastTheEdge(row, main.contentItem, [])
            compare(out.length, 0, "past " + main.contentItem.width + " px: " + out.join(", "))
        }
        main.width = 384

        const folder = Bridge.recordingFolder
        stop.clicked()
        verify(!Bridge.logActive, "the log stopped")
        verify(!stop.visible && !readout.visible)
        verify(start.visible && find(main.contentItem, "headerMore").visible, "Start log and the menu again")
        const recordings = find(main.contentItem, "recordingsPage")
        compare(main.currentPage, main.recordingsPage, "on Recordings")
        tryVerify(() => recordings.viewing, 5000, "the log's folder opens")
        compare(recordings.openedTitle, Bridge.recordingRow(folder).title)

        const livePage = 2
        main.gotoPage(livePage)
        start.clicked()
        verify(Bridge.logActive, "a second log runs")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting && !Bridge.logActive, 5000,
                  "the disconnect ends the log")
        compare(main.currentPage, livePage, "still on Live")
    }

    function test_thePhonesStatusAndProfileRow() {
        const main = phoneMain()
        const word = find(main.contentItem, "linkPillText")
        const chevron = find(main.contentItem, "linkPillChevron")
        verify(chevron.visible, "a button, marked")
        compare(Harness.connectNow("mock://demo"), "")
        tryCompare(word, "text", "Connected", 5000)
        verify(!chevron.visible, "not where it would squeeze a connected phone's address")
        main.width = 600
        waitForRendering(main.contentItem)
        verify(chevron.visible, "with 420 px of header it shows beside the address")
        main.width = 384
        waitForRendering(main.contentItem)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        const row = Bridge.recordingRow(Harness.recordingFixtures + "/findings")
        compare(Harness.connectNow(row.uri), "")
        tryCompare(word, "text", "Replaying", 5000)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)

        main.openConnect()
        const settings = find(main.contentItem, "settingsPage")
        const segments = find(settings, "profileSegments")
        verify(segments.visible, "the three profiles are one segmented row")
        compare(find(settings, "profile_default").text, "Default")
        compare(find(settings, "profile_raw").text, "Raw")
        compare(find(settings, "profile_uds-generic").text, "UDS DIDs")
        verify(find(settings, "profile_default").selected)
        find(settings, "profile_raw").clicked()
        verify(find(settings, "profile_raw").selected && !find(settings, "profile_default").selected)
        compare(settings.uriPart.profileChoice, "raw")
    }

    function test_replayConnectsInOneTapAndLandsOnLive() {
        const main = mainAt(384, 800)
        main.gotoPage(main.recordingsPage)
        const row = Bridge.recordingRow(Harness.recordingFixtures + "/findings")
        verify(row.uri.startsWith("replay://"), "a replay address: " + row.uri)
        main.replayRecording(row.uri)
        tryVerify(() => Bridge.connected, 10000, "the replay connects")
        compare(Bridge.currentUri, row.uri)
        tryCompare(main, "currentPage", main.livePage, 2000, "on Live once it connects")
        compare(find(main.contentItem, "settingsPage").connectPart.uriField.text, row.uri, "Settings shows it")
    }

    function test_aReplayWithItsOwnSignalFileLandsOnLive() {
        const main = mainAt(384, 800)
        main.gotoPage(main.recordingsPage)
        main.replayPending = main.replayKey(" replay://C:/r/own?profile=obd2")
        Bridge.connectResult("replay://C:/r/own?profile=own-0123abcd", "")
        compare(main.currentPage, main.livePage, "the address the bridge opened")
        compare(main.replayPending, "", "nothing left waiting")
    }

    function test_aFailedReplayShowsSettingsWithItsReason() {
        const main = mainAt(384, 800)
        main.gotoPage(main.recordingsPage)
        const settings = find(main.contentItem, "settingsPage")
        const uri = "replay://" + Harness.recordingFixtures + "/no-such-recording?profile=obd2"
        main.replayRecording(uri)
        tryVerify(() => settings.connectPart.errorLabel.text !== "", 10000, "the refusal arrives")
        verify(!Bridge.connected, "nothing connected")
        compare(main.currentPage, main.settingsPage, "on Settings, not Live")
        verify(settings.connectPart.errorLabel.visible, "the refusal shows")
        compare(settings.shownKey, "connection", "the Connection page")
        compare(settings.connectPart.uriField.text, uri, "the address in the field")
        verify(settings.connectPart.errorLabel.text !== "", "with its reason")
        compare(main.replayPending, "", "nothing left waiting")
        verify(main.goBack(), "Back is the app's")
        compare(main.currentPage, main.recordingsPage, "back to Recordings")
    }

    function test_aNarrowTopBarMovesDisconnectIntoItsMenu_data() {
        return [{ tag: "360", w: 360, h: 800, narrow: true }, { tag: "412", w: 412, h: 915, narrow: true },
                { tag: "800", w: 800, h: 360, narrow: false }, { tag: "915", w: 915, h: 412, narrow: false }]
    }
    function test_aNarrowTopBarMovesDisconnectIntoItsMenu(data) {
        const main = mainAt(data.w, data.h)
        main.testMobile = true
        main.font.pixelSize = 16
        const more =find(main.contentItem, "headerMore")
        const disconnect = find(main.contentItem, "disconnectButton")
        verify(!more.visible, "nothing to overflow without a session")
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        tryVerify(() => find(main.contentItem, "startLogButton").visible, 5000, "connected")
        verify(waitForPolish(main), "laid out")
        compare(more.visible, data.narrow, "the menu button shows on a narrow bar only")
        compare(disconnect.visible, !data.narrow, "and Disconnect shows beside it on a wide one")
        const row = find(main.contentItem, "headerRow")
        for (const name of ["startLogButton", "armedButton"]) {
            const b = find(main.contentItem, name)
            verify(b.visible, name + " stays on the bar")
            const right = b.mapToItem(row, b.width, 0).x
            verify(right <= row.width + 0.5, name + " inside the bar: " + right + " of " + row.width)
        }
        if (!data.narrow)
            return
        verify(more.width * Theme.zoom >= 47.5 && more.height * Theme.zoom >= 47.5,
               "48 dp: " + more.width + " x " + more.height)
        const pillText = find(main.contentItem, "linkPillText")
        verify(!pillText.truncated, "the state word fits: " + pillText.text)
        const menu = find(more, "headerMoreMenu")
        more.clicked()
        tryVerify(() => menu.opened, 2000, "the menu opens")
        const item = find(menu.contentItem, "moreDisconnect")
        verify(item.implicitHeight >= 48, "its rows are 48 dp")
        verify(find(menu.contentItem, "moreActivity"), "with Activity")
        menu.close()
    }

    function test_theHeadersConnectGivesWayToTheList_data() {
        return [{ tag: "dash", w: 384, h: 832, page: "dashboardPage" },
                { tag: "home", w: 1280, h: 720, page: "homePage" }]
    }
    function test_theHeadersConnectGivesWayToTheList(data) {
        const main = mainAt(data.w, data.h)
        const header = find(main.contentItem, "disconnectButton")
        if (data.tag === "dash") {
            find(main.contentItem, "dashboardPage").form = "phone"
            main.gotoPage(main.dashboardPage)
            tryVerify(() => find(main.contentItem, "dashboardPage").connectShown, 3000, "Dash shows its connect list")
        } else {
            find(main.contentItem, "settingsPage").connectFromPart.recentUris = ["mock://demo"]
            main.gotoPage(main.homePage)
            tryCompare(find(main.contentItem, "homeConnectList"), "chosen", "mock://demo", 2000, "a recent row is chosen")
            verify(find(find(main.contentItem, "homeConnectList"), "connectGo").highlighted, "the list's Connect is the primary")
        }
        verify(header.visible, "the header's Connect... shows")
        verify(!header.highlighted, "secondary on the list's page")
        verify(!header.flat, "a secondary, not a quiet one")
        main.gotoPage(main.livePage)
        verify(header.highlighted, "primary elsewhere")
    }

    function dashListMain(recents) {
        const main = mainAt(384, 832)
        const dash = find(main.contentItem, "dashboardPage")
        dash.form = "phone"
        const settings = find(main.contentItem, "settingsPage")
        settings.connectFromPart.recentUris = recents
        main.gotoPage(main.dashboardPage)
        tryVerify(() => findChild(dash, "dashConnectList") !== null, 3000, "the list loads")
        settings.j2534Devices = []
        settings.serialPorts = []
        settings.canInterfaces = []
        settings.bluetoothAdapters = []
        verify(waitForPolish(main), "laid out")
        return main
    }

    function test_theHeadersConnectOnDashConnectsTheSelectedRowInPlace() {
        const main = dashListMain(["mock://demo"])
        const list = find(main.contentItem, "dashConnectList")
        tryCompare(list, "chosen", "mock://demo", 2000, "a row is selected")
        compare(find(main.contentItem, "disconnectButton").text, qsTr("Connect"), "no ellipsis: it connects in place")
        find(main.contentItem, "disconnectButton").clicked()
        tryVerify(() => Bridge.connected, 5000, "it connects")
        compare(main.currentPage, main.dashboardPage, "still on Dash")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
    }

    function test_theHeadersConnectOnDashKeepsConnectingInPlaceAfterSwipes() {
        const main = dashListMain(["mock://demo"])
        const dash = find(main.contentItem, "dashboardPage")
        dash.doc = { format: 2, pages: [{ name: "A", cells: [] }, { name: "B", cells: [] }] }
        const swipe = find(main.contentItem, "dashPages")
        tryCompare(swipe, "count", 2)
        const header = find(main.contentItem, "disconnectButton")
        for (const to of [1, 0, 1, 0]) {
            swipe.setCurrentIndex(to)
            tryCompare(dash, "pageIndex", to)
            tryVerify(() => swipe.shownList !== null && swipe.shownList.chosen === "mock://demo", 3000)
            verify(waitForPolish(main), "laid out")
            verify(swipe.headerConnects, "page " + to + ": the bar connects in place")
            compare(header.text, qsTr("Connect"), "page " + to + ": no ellipsis")
        }
        header.clicked()
        tryVerify(() => Bridge.connected, 5000, "it connects")
        compare(main.currentPage, main.dashboardPage, "still on Dash")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
    }

    function test_theHeadersConnectOnDashWithNoRowOpensSettings() {
        const main = dashListMain([])
        const list = find(main.contentItem, "dashConnectList")
        compare(list.chosen, "", "no row to connect")
        compare(find(main.contentItem, "disconnectButton").text, qsTr("Connect…"), "the ellipsis: it opens Settings")
        find(main.contentItem, "disconnectButton").clicked()
        compare(main.currentPage, main.settingsPage)
        verify(!Bridge.connected && !Bridge.connecting)
    }

    function test_aFailedHeaderConnectOnDashStaysWithItsWords() {
        const main = dashListMain(["mock://demo?profile=no-such-profile"])
        const list = find(main.contentItem, "dashConnectList")
        tryCompare(list, "chosen", "mock://demo?profile=no-such-profile", 2000)
        find(main.contentItem, "disconnectButton").clicked()
        tryVerify(() => list.errorText !== "", 5000, "the refusal's words")
        verify(find(list, "connectError").text !== "", "shown on Dash")
        compare(main.currentPage, main.dashboardPage, "still on Dash")
        verify(!Bridge.connected, "nothing connected")
    }

    function test_aRefusedRowOnDashSaysWhyAndConnectsNothing() {
        const main = dashListMain(["elm327://COM5"])
        const settings = find(main.contentItem, "settingsPage")
        const list = find(main.contentItem, "dashConnectList")
        settings.saveVehicles(VehicleBook.setPicks(VehicleBook.add(settings.vehicles, "Car"),
                                                   ["obd2", "plugin.gone.base"]))
        compare(settings.picksPart.together.reads, "refused")
        const words = settings.picksPart.together.words
        tryCompare(list, "chosen", "elm327://COM5", 2000)
        compare(find(main.contentItem, "disconnectButton").text, qsTr("Connect"), "it still tries in place")
        find(main.contentItem, "disconnectButton").clicked()
        compare(list.errorText, words, "the refusal's words on the list")
        compare(find(list, "connectError").text, words, "shown on Dash")
        compare(main.currentPage, main.dashboardPage, "still on Dash")
        verify(!Bridge.connecting && !Bridge.connected, "nothing connects")
    }

    function test_theHeadersConnectOnTheDesktopDashOpensSettings() {
        const main = mainAt(1280, 720)
        find(main.contentItem, "settingsPage").connectFromPart.recentUris = ["mock://demo"]
        find(main.contentItem, "dashboardPage").form = "desktop"
        main.gotoPage(main.dashboardPage)
        const header = find(main.contentItem, "disconnectButton")
        verify(!find(main.contentItem, "dashboardPage").connectShown, "the desktop Dash has no connect list")
        compare(header.text, qsTr("Connect…"), "the ellipsis: it opens Settings")
        header.clicked()
        compare(main.currentPage, main.settingsPage)
        verify(!Bridge.connected && !Bridge.connecting)
    }

    function test_aSecondPressWhileConnectingDoesNothingNew() {
        const main = dashListMain(["mock://demo"])
        const list = find(main.contentItem, "dashConnectList")
        tryCompare(list, "chosen", "mock://demo", 2000)
        let asked = 0
        list.connectTo.connect(() => ++asked)
        verify(list.connectChosen(), "the first press connects")
        verify(list.connectChosen(), "the second is taken")
        compare(asked, 1, "one connect")
        compare(main.currentPage, main.dashboardPage)
        tryVerify(() => Bridge.connected, 5000)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
    }

    function test_theHeadersConnectOnAnotherPageStillOpensSettings() {
        const main = dashListMain(["mock://demo"])
        main.gotoPage(main.livePage)
        compare(find(main.contentItem, "disconnectButton").text, qsTr("Connect…"), "the ellipsis off Dash")
        find(main.contentItem, "disconnectButton").clicked()
        compare(main.currentPage, main.settingsPage)
        verify(!Bridge.connected && !Bridge.connecting)
    }

    function test_aConnectFromOtherAddressAndALogRoundTripKeepBackGoingToTheSender() {
        const main = phoneMain()
        const settings = find(main.contentItem, "settingsPage")
        main.gotoPage(main.dashboardPage)
        main.openConnectFromDash()
        compare(main.currentPage, main.settingsPage)
        verify(settings.backLeaves, "Back leaves for Dash")
        settings.connectFromPart.requestConnect("mock://demo?profile=no-such-profile")
        tryVerify(() => find(settings, "errorShowLog").visible, 5000, "the refusal")
        settings.logRequested()
        compare(main.currentPage, main.logPage)
        main.logBack()
        compare(main.currentPage, main.settingsPage, "the Log's back arrow")
        verify(settings.backLeaves, "still leaving for Dash")
        verify(main.goBack(), "Back is taken")
        compare(main.currentPage, main.dashboardPage, "where it came from, not the Log")
        verify(!settings.backLeaves, "and the flag is spent")
        main.openConnectFromDash()
        compare(main.currentPage, main.settingsPage)
        settings.connectPart.uriField.text = "mock://demo"
        settings.connectFromPart.requestConnect("mock://demo")
        tryCompare(main, "currentPage", main.dashboardPage, 10000, "back on Dash with the gauges")
        verify(!settings.backLeaves)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        main.gotoPage(main.dashboardPage)
        main.openConnectFromDash()
        find(find(settings, "settingsConnectionPage"), "settingsBack").clicked()
        compare(main.currentPage, main.dashboardPage, "the arrow does what Back does")
    }

    function checkedTabs(bar) {
        const on = []
        for (let i = 0; i < bar.count; ++i) {
            if (bar.itemAt(i).checked)
                on.push(bar.itemAt(i).text)
        }
        return on.join()
    }

    function test_theTabBarHasFivePagesAndThePhoneOpensOnDash() {
        const main = phoneMain()
        const bar = find(main.contentItem, "tabBar")
        tryVerify(() => bar.visible, 2000, "the tab bar shows")
        compare(main.currentPage, main.dashboardPage, "a phone opens on Dash")
        const pages = [main.dashboardPage, 2, 3, main.recordingsPage, main.settingsPage]
        const names = ["Dash", "Live", "Codes", "Recs", "Settings"]
        compare(bar.count, names.length)
        for (let i = names.length - 1; i >= 0; --i) {
            const tab = bar.itemAt(i)
            compare(tab.text, names[i])
            mouseClick(tab)
            tryCompare(main, "currentPage", pages[i], 2000, names[i] + "'s page")
            compare(checkedTabs(bar), names[i], "only its own tab is marked")
            verify(find(tab, "tabMark_" + pages[i]).visible, names[i] + "'s mark")
        }
        const pill = find(main.contentItem, "linkPill")
        mouseClick(pill)
        tryCompare(main, "currentPage", main.logPage, 2000, "the status opens the Log")
        compare(checkedTabs(bar), "", "no tab is the Log's")
        mouseClick(bar.itemAt(0))
        tryCompare(main, "currentPage", main.dashboardPage, 2000, "the last tab still answers")
        compare(checkedTabs(bar), "Dash")
    }

    function test_aNarrowedWindowLeavesHomeForDash() {
        const main = mainAt(1400, 800)
        verify(waitForPolish(main), "laid out")
        compare(main.currentPage, 0, "the desktop opens on Home")
        main.width = 500
        tryCompare(main, "currentPage", main.dashboardPage, 2000)
        main.width = 1400
        tryVerify(() => !find(main.contentItem, "tabBar").visible, 2000, "the sidebar again")
        compare(main.currentPage, main.dashboardPage, "and the page stays")
        const labels = []
        function walk(item) {
            if (item.label !== undefined && item.active !== undefined)
                labels.push(item.label)
            for (const c of item.children)
                walk(c)
        }
        walk(main.contentItem)
        verify(labels.indexOf("Activity") >= 0, "the sidebar lists Activity: " + labels)
        verify(labels.indexOf("Log") < 0, "no Log entry: " + labels)
    }

    function test_theStatusReadsTheStateAndTheAddress_data() {
        return [{ tag: "67 %", zoom: 0.67 }]
    }

    function test_theStatusReadsTheStateAndTheAddress(data) {
        const main = phoneMain()
        Theme.zoom = data.zoom
        verify(waitForPolish(main), "laid out")
        const state = find(main.contentItem, "linkPillText")
        const address = find(main.contentItem, "linkPillAddress")
        const pill = find(main.contentItem, "linkPill")
        const row = find(main.contentItem, "headerRow")
        compare(state.text, "No session")
        verify(!address.visible, "no address without a session")
        verify(onGlass(pill, main).height >= 48 - 0.5,
               "a touch's size: " + onGlass(pill, main).height)

        compare(Harness.connectNow("mock://demo"), "", "connects")
        tryCompare(state, "text", "Connected", 5000)
        compare(address.text, "· mock://demo")
        waitForRendering(main.contentItem)
        verify(address.visible && !find(main.contentItem, "linkPillText").truncated,
               "the address shows and the word keeps its width")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        const long = "mock://a-long-name-for-an-adapter-that-cannot-fit-beside-the-buttons"
        compare(Harness.connectNow(long), "", "the long one connects")
        tryCompare(state, "text", "Connected", 5000)
        waitForRendering(main.contentItem)
        verify(address.truncated, "the address elides")
        verify(!state.truncated && state.width >= state.implicitWidth - 0.5, "the word doesn't")
        compare(pastTheEdge(row, main.contentItem, []).length, 0, "the row fits")
    }
}
