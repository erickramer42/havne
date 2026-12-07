
import QtCore
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneViewer"

    function test_theConditionsPanelFitsAPhone_data() {
        return [{ tag: "384", w: 384 }, { tag: "320", w: 320 }]
    }
    function test_theConditionsPanelFitsAPhone(data) {
        const main = mainAt(data.w, 832)
        main.font.pixelSize = 16
        const page = find(main.contentItem, "recordingsPage")
        main.gotoPage(stackIndex(page))
        page.openPart.open({ title: "Conditions", uri: "replay://x?profile=obd2", source: "",
                    folder: Harness.recordingFixtures + "/conditions", profile: "obd2" })
        tryVerify(() => find(page, "chartFrame").visible, 10000, "the recording opens")
        verify(waitForPolish(main), "laid out")
        const fits = (item, name) => {
            const top = item.mapToItem(main.contentItem, 0, 0).y
            const bottom = item.mapToItem(main.contentItem, 0, item.height).y
            verify(bottom - top >= 47.5, name + " is " + (bottom - top) + " tall")
            const right = item.mapToItem(main.contentItem, item.width, 0).x
            verify(right <= main.contentItem.width + 0.5, name + " ends at " + right)
        }
        fits(find(page, "jumpConditions"), "jumpConditions")
        find(page, "jumpConditions").clicked()
        verify(waitForPolish(main), "laid out")
        verify(find(page, "conditionsPanel").visible, "the panel is up")
        verify(!find(page, "chartFrame").visible, "in the chart's place")
        fits(find(page, "conditionsClose"), "conditionsClose")
        const list = find(page, "conditionList")
        tryVerify(() => list.itemAtIndex(2) !== null && list.itemAtIndex(2).width > 0, 2000,
                  "the rows are laid out")
        for (let i = 0; i < 3; ++i) {
            const row = list.itemAtIndex(i)
            fits(find(row, "conditionRowArea"), "row " + i)
            for (const name of ["conditionTime", "conditionName", "conditionLength"]) {
                const label = find(row, name)
                const right = label.mapToItem(main.contentItem, label.width, 0).x
                verify(right <= main.contentItem.width + 0.5, name + " of row " + i + " ends at " + right)
            }
        }
        const long = "Coolant over the limit at idle in summer"
        compare(ConditionBook.nameBytes(long), ConditionBook.maxName)
        const panel = find(page, "conditionsPanel")
        panel.spans = page.conditionList.map(s => Object.assign({}, s, { name: long }))
        tryVerify(() => list.itemAtIndex(0) !== null && find(list.itemAtIndex(0), "conditionName").text
                  === long, 2000, "the rows take the long name")
        verify(waitForPolish(main), "laid out")
        for (let i = 0; i < 3; ++i) {
            const row = list.itemAtIndex(i)
            for (const name of ["conditionName", "conditionLength"]) {
                const label = find(row, name)
                verify(!label.truncated, name + " of row " + i + " is whole: " + label.text)
                const right = label.mapToItem(main.contentItem, label.width, 0).x
                verify(right <= main.contentItem.width + 0.5, name + " of row " + i + " ends at " + right)
                verify(label.mapToItem(row, 0, label.height).y <= row.height + 0.5, name + " inside its row")
            }
        }
        panel.spans = Qt.binding(() => page.conditionList)
        page.cursorsPart.setView(0, 2000)
        mouseClick(find(list.itemAtIndex(0), "conditionRowArea"))
        verify(!page.conditionsOpen, "the panel gives the chart back")
        verify(waitForPolish(main), "laid out")
        verify(find(page, "chartFrame").visible)
        compare(page.viewT0, 11376)
        compare(page.cursorMs, 7251)
    }

    function wideRecording(name, count) {
        const n = count || 12
        const folder = Harness.writeFramesRecording(name, 1, 100000)
        verify(folder !== "", "the folder is made")
        let header = "ecuio session recording, format 2 (ADR-0049)\n"
                     + "started  2026-11-03 10:00:00.000 (local time)\n"
                     + "utc  2026-11-03T16:00:00.000Z\ncore  0.3.6\n"
                     + "uri  socketcan://vcan0?profile=raw\nprofile  raw\n"
        let rows = "host_us,signal,value,unit\n"
        for (let s = 1; s <= n; ++s)
            header += "signal  Signal " + s + ",number,V,0,0\n"
        for (let t = 1; t <= 3; ++t) {
            for (let s = 1; s <= n; ++s)
                rows += (t * 100000) + ",Signal " + s + "," + s + ",V\n"
        }
        header += "\n10:00:01.000  +1.000  end  havne-cli: seconds: 1 frames, " + (3 * n) + " values, "
                  + "0 records dropped, 0 notes dropped\n"
        Harness.writeScratchFile(name + "/events.log", header)
        Harness.writeScratchFile(name + "/signals.csv", rows)
        return folder
    }

    function scrollersOf(page) {
        const found = []
        const walk = item => {
            for (const child of item.children) {
                if (!child.visible)
                    continue
                if (child.flickableDirection !== undefined && child.interactive
                        && child.contentHeight > child.height + 0.5)
                    found.push(child.objectName || String(child))
                walk(child)
            }
        }
        walk(page)
        return found
    }

    function test_theSplittersGripWorksUnderItBesideTheJumpRow() {
        const v = uprightViewer({ title: "Pulls", uri: "replay://x?profile=obd2", source: "",
                                  folder: Harness.recordingFixtures + "/pull-twice", profile: "obd2" })
        const main = v.main
        const page = v.page
        const splitter = find(page, "chartSplitter")
        tryVerify(() => splitter.visible, 5000, "the splitter shows")
        verify(find(page, "jumpRow").visible, "the Jump row is under the chart")
        tryVerify(() => find(page, "jumpNext_pull").enabled, 10000, "the pulls are found")
        compare(page.chartHeight, -1, "the chart's height is its own")
        const root = main.contentItem
        const foot = splitter.mapToItem(root, 0, splitter.height).y
        const button = find(page, "jumpNext_pull")
        verify(button.visible, "a Jump button")
        const x = button.mapToItem(root, button.width / 2, 0).x
        const seq = touchEvent(root)
        seq.press(0, root, x, foot + 16).commit()
        verify(!button.pressed, "no Jump button takes the press meant for the grip")
        for (let d = 4; d <= 48; d += 4)
            seq.move(0, root, x, foot + 16 - d).commit()
        seq.release(0, root, x, foot + 16 - 48).commit()
        verify(page.chartHeight > 0, "the drag from the grip's lower reach set the height: " + page.chartHeight)
    }

    function test_aPhoneUprightPinsTheChartAndScrollsOneList() {
        const v = uprightViewer({ title: "Wide", uri: "socketcan://vcan0?profile=raw", source: "",
                                  folder: wideRecording("pv-a-wide", 100), profile: "raw" })
        const main = v.main
        const page = v.page
        const scroll = find(page, "recordingsScroll")
        const rows = find(page, "signalRows")
        verify(page.pinnedViewer, "the viewer is pinned")
        verify(!scroll.interactive, "the page itself never scrolls")
        const glass = name => find(page, name).mapToItem(main.contentItem, 0, 0).y
        const pinned = ["openedTitle", "chartFrame", "chartSplitter"]
        const before = pinned.map(glass)
        const splitter = find(page, "chartSplitter")
        const pinnedFoot = splitter.mapToItem(main.contentItem, 0, splitter.height).y
        const listTop = rows.mapToItem(main.contentItem, 0, 0).y
        const listFoot = rows.mapToItem(main.contentItem, 0, rows.height).y
        const pageFoot = scroll.mapToItem(main.contentItem, 0, scroll.height).y
        const firstTop = rows.itemAtIndex(0).mapToItem(main.contentItem, 0, 0).y
        console.log("pinned view at 384 x 832: the pinned part ends at " + pinnedFoot
                    + ", the list runs " + listTop + " to " + listFoot + " of " + pageFoot
                    + ", rows at first sight " + ((listFoot - firstTop) / page.rowHeight).toFixed(1)
                    + ", with the head scrolled off " + ((listFoot - listTop) / page.rowHeight).toFixed(1))
        verify(listTop >= pinnedFoot, "the list under the splitter")
        verify(listFoot >= pageFoot - Theme.pageMargin - 1 && listFoot <= pageFoot + 0.5,
               "the list's foot is the page's: " + listFoot + " of " + pageFoot)
        verify(firstTop > glass("recordingFilter"), "the head over the rows")
        verify(!find(page, "recordingInfo").visible, "About waits for its view")
        compare(scrollersOf(page).join(", "), "signalRows", "Values: the rows alone scroll")

        const kept = page.chartHeight
        page.chartHeight = 2000
        verify(waitForPolish(main), "a tall chart")
        const tallFoot = splitter.mapToItem(main.contentItem, 0, splitter.height).y
        verify(tallFoot <= pageFoot - 2 * page.rowHeight + 0.5, "the splitter ends at " + tallFoot)
        verify(rows.height >= 2 * page.rowHeight - 1, "two rows still show: " + rows.height)
        compare(scroll.contentY, 0, "the page stays")
        page.chartHeight = kept
        verify(waitForPolish(main), "the chart's height again")
        compare(splitter.mapToItem(main.contentItem, 0, splitter.height).y, pinnedFoot, "as it was")

        mouseDrag(rows, rows.width / 2, rows.height - 30, 0, -250)
        tryVerify(() => rows.contentY > rows.originY + 40, 3000, "the swipe scrolls the rows")
        tryVerify(() => !rows.moving, 5000, "the rows settle")
        compare(pinned.map(glass).join(", "), before.join(", "), "the title row and the chart stay")
        compare(scroll.contentY, 0, "the page stays")
        rows.positionViewAtEnd()
        verify(waitForPolish(main), "at the end")
        const last = rows.itemAtIndex(rows.count - 1)
        verify(last !== null && last.mapToItem(main.contentItem, 0, last.height).y <= listFoot + 0.5,
               "the last row is reached")
        compare(pinned.map(glass).join(", "), before.join(", "), "the title row and the chart stay at the end")
        rows.positionViewAtBeginning()
        verify(waitForPolish(main), "back at the start")

        const signalFilter = find(page, "recordingFilter").filter
        signalFilter.text = "Signal 1"
        const count = find(page, "filterCount")
        tryVerify(() => count.visible && rows.count > 0 && rows.count < 100, 2000, "the filter narrows the rows")
        verify(waitForPolish(main), "filtered")
        rows.positionViewAtEnd()
        verify(waitForPolish(main), "at the filtered end")
        const countTop = count.mapToItem(main.contentItem, 0, 0).y
        const lastShown = rows.itemAtIndex(rows.count - 1)
        verify(countTop >= lastShown.mapToItem(main.contentItem, 0, lastShown.height).y - 0.5
               && count.mapToItem(main.contentItem, 0, count.height).y <= listFoot + 0.5,
               "the count under the last row, inside the list: " + countTop)
        compare(rows.mapToItem(main.contentItem, 0, rows.height).y, listFoot, "the list keeps its foot")
        signalFilter.text = ""
        tryVerify(() => !count.visible && rows.count === 100, 2000, "the filter cleared")
        rows.positionViewAtBeginning()
        verify(waitForPolish(main), "back at the start again")

        find(page, "detailView_frames").clicked()
        const table = find(page, "viewerFrameTable")
        tryVerify(() => table.visible && find(table, "frameList").count > 0, 10000, "Frames: the table")
        verify(waitForPolish(main), "Frames laid out")
        verify(!rows.visible, "the rows give way to the table")
        verify(scrollersOf(page).length <= 1, "Frames: one list at most: " + scrollersOf(page).join(", "))
        const tableFoot = table.mapToItem(main.contentItem, 0, table.height).y
        verify(tableFoot >= pageFoot - Theme.pageMargin - 1 && tableFoot <= pageFoot + 0.5,
               "the table's foot is the page's: " + tableFoot + " of " + pageFoot)
        const names = find(table, "frameColumnNames")
        const firstFrame = find(table, "frameList").itemAtIndex(0)
        verify(names.mapToItem(main.contentItem, 0, 0).y > glass("framesFilterToggle"),
               "the column names under the head's tools")
        const namesGap = firstFrame.mapToItem(main.contentItem, 0, 0).y
                         - names.mapToItem(main.contentItem, 0, names.height).y
        verify(namesGap >= -0.5 && namesGap <= 4.5, "and right over the first frame: " + namesGap)
        const listInTable = find(table, "frameList").mapToItem(table, 0, 0).y
        verify(listInTable <= 4.5, "the names left no gap at the table's top: " + listInTable)

        find(page, "detailView_about").clicked()
        const findings = find(page, "findingList")
        tryVerify(() => findings.visible && findings.contentY <= findings.originY + 0.5, 2000, "About")
        verify(waitForPolish(main), "About laid out")
        verify(!rows.visible && !table.visible, "the rows and the table give way to About")
        const info = find(page, "recordingInfo")
        const infoTop = info.mapToItem(main.contentItem, 0, 0).y
        const infoFoot = info.mapToItem(main.contentItem, 0, info.height).y
        verify(info.visible && infoTop >= pinnedFoot && infoFoot <= pageFoot + 0.5,
               "the recording's line on screen with no scroll: " + infoTop + " to " + infoFoot)
        verify(!find(page, "aboutHeading").visible, "the switch names About, no heading does")
        verify(scrollersOf(page).length <= 1, "About: one list at most: " + scrollersOf(page).join(", "))
        compare(pinned.map(glass).join(", "), before.join(", "), "the chart stays in every view")
        find(page, "detailView_values").clicked()
        verify(waitForPolish(main), "Values again")
        verify(rows.visible && !info.visible, "Values: the rows, About gone")
    }

    function test_aRecordingWithoutFramesShowsTwoViews() {
        const folder = Harness.importCsvFixture("logger-a", "20261105-220324 Logger A")
        verify(folder !== "", "the fixture imports")
        const v = uprightViewer({ title: "Logger A", uri: "", source: "", folder: folder, profile: "" })
        verify(v.page.pinnedViewer, "pinned")
        verify(!find(v.page, "detailView_frames").visible, "no Frames")
        verify(find(v.page, "detailView_values").visible && find(v.page, "detailView_about").visible,
               "Values and About")
        find(v.page, "detailView_about").clicked()
        verify(waitForPolish(v.main), "About laid out")
        verify(find(v.page, "recordingInfo").visible, "About shows the recording's line")
    }

    function test_aDecodeChosenInAboutStaysInAbout() {
        const v = uprightViewer({ title: "Findings", uri: "replay://x?profile=raw", source: "",
                                  folder: Harness.recordingFixtures + "/findings", profile: "raw" })
        const page = v.page
        find(page, "detailView_about").clicked()
        verify(waitForPolish(v.main), "About laid out")
        const choice = find(page, "decodeChoice")
        verify(choice.visible, "the decode choice in About")
        const obd2 = choice.indexOfValue("obd2")
        verify(obd2 > 0, "obd2 is offered")
        choice.activated(obd2)
        const info = find(page, "recordingInfo")
        tryVerify(() => info.visible && info.text.indexOf("through obd2") > 0, 10000, "decoded through obd2")
        verify(page.aboutShown, "still About")
        compare(choice.currentIndex, obd2, "the choice kept")
        find(page, "detailView_values").clicked()
        verify(!choice.visible, "Values: no choice")
        find(page, "detailView_about").clicked()
        tryCompare(choice, "currentIndex", obd2, 2000, "the choice as decoded when About shows again")
        page.openPart.backToList()
        page.openPart.open({ title: "Findings", uri: "replay://x?profile=raw", source: "",
                    folder: Harness.recordingFixtures + "/findings", profile: "raw" })
        tryVerify(() => find(page, "signalRows").visible, 10000, "a recording opened from the list")
        compare(page.detailView, "values", "opens at Values")
    }

    function test_theSideViewFollowsTheSwitch() {
        const main = mainAt(832, 384)
        const page = find(main.contentItem, "recordingsPage")
        main.gotoPage(stackIndex(page))
        page.openPart.open({ title: "Findings", uri: "replay://x?profile=raw", source: "",
                    folder: Harness.recordingFixtures + "/findings", profile: "raw" })
        const chart = find(page, "chartFrame")
        tryVerify(() => chart.visible, 10000, "the recording opens")
        verify(waitForPolish(main), "laid out")
        verify(Theme.shortLayout && page.chartMaximized, "on its side the chart has the page")
        const table = find(page, "viewerFrameTable")
        const frames = find(page, "detailView_frames")
        const values = find(page, "detailView_values")
        const scroll = find(page, "recordingsScroll")
        verify(!table.visible, "Values: no table")
        verify(frames.visible, "the switch shows on its side")
        verify(frames.mapToItem(scroll, 0, 0).y > chart.mapToItem(scroll, 0, 0).y + chart.height - 1,
               "in the zoom row, under the chart")
        tap(frames, frames.width / 2, frames.height / 2)
        tryVerify(() => page.framesShown && table.visible, 2000, "Frames: the table")
        verify(waitForPolish(main), "laid out")
        verify(!chart.visible, "and no chart")
        verify(page.chartMaximized, "still the side view")
        tryVerify(() => find(table, "frameList").count > 0, 10000, "the rows")
        const foot = table.mapToItem(scroll, 0, table.height).y
        verify(foot >= scroll.height - Theme.pageMargin - 1 && foot <= scroll.height + 0.5,
               "the table runs to the page's foot: " + foot + " of " + scroll.height)
        verify(table.height >= 3 * Theme.touchTarget, "the table is " + table.height)
        verify(values.visible && frames.mapToItem(scroll, 0, 0).y < table.mapToItem(scroll, 0, 0).y,
               "the switch above the table")
        tap(values, values.width / 2, values.height / 2)
        tryVerify(() => !page.framesShown && chart.visible, 2000, "Values: the chart again")
        verify(!table.visible, "no table")
    }

    function test_theBluetoothAskWaitsForSettingsToBeSeen() {
        const main = mainAt(1400, 800)
        verify(waitForPolish(main), "laid out")
        const page = find(main.contentItem, "settingsPage")
        verify(main.currentPage !== main.settingsPage, "the app opens elsewhere")
        verify(!page.visible, "Settings is hidden")
        compare(page.bluetoothAsks, 0, "no ask at launch")
        main.gotoPage(main.settingsPage)
        tryCompare(page, "shownKey", "connection")   // wide: Connection beside the list
        compare(page.bluetoothAsks, 1, "seen: one ask")
    }

    function test_thePagesKeepOffTheBottomInsetBesideTheSidebar() {
        const main = mainAt(832, 384)
        main.testInsets = { left: 0, top: 24, right: 0, bottom: 30 }
        verify(waitForPolish(main), "laid out")
        verify(!find(main.contentItem, "tabBar").visible, "the sidebar instead")
        const home = find(main.contentItem, "homePage")
        main.gotoPage(stackIndex(home))
        verify(waitForPolish(main), "laid out")
        const r = onGlass(home.parent, main)
        verify(r.y + r.height <= main.contentItem.height - 30 + 0.5,
               "the pages end at " + (r.y + r.height) + " of " + main.contentItem.height)
    }
}
