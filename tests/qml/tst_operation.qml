import QtQuick
import QtTest
import App

TestCase {
    id: testCase
    name: "Operation"
    when: windowShown
    width: 320
    height: 1600

    readonly property var dumpPlan: ({ index: 0, id: "copy", title: "Copy the calibration", kind: "dump",
                                       ecu: "0x7E8", restores: false, restoreOnly: false })
    readonly property var flashPlan: ({ index: 1, id: "write", title: "Write the calibration", kind: "flash",
                                        ecu: "0x7E8", restores: true, restoreOnly: false })
    readonly property var heldEntry: ({ channel: 0, ecu: "0x7E8", state: "needed", restore: false,
                                        image: "", words: "" })
    readonly property var lines: [
        { key: "power-read", words: "Keep the battery charged.", action: false },
        { key: "road-use", words: "Don't drive it until it ends.", action: true },
        { key: "own-restore", words: "An own restore is optional.", action: true },
        { key: "clear-caused", words: "It may fail an inspection.", action: true }
    ]

    Component {
        id: panelMaker
        OperationPanel { width: 320 }
    }
    Component {
        id: pageMaker
        DiagnosticsPage { width: 320; height: 1600 }
    }
    Component {
        id: bandMaker
        HeldBand { width: 320 }
    }
    Component {
        id: questionMaker
        WriteQuestion { width: 320 }
    }
    Component {
        id: mainComponent
        Main {}
    }
    SignalSpy { id: spy }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
    }
    function cleanup() {
        spy.target = null
        spy.signalName = ""
        spy.clear()
        WriteGuard.writing = Qt.binding(() => Bridge.operation.writing)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
    }
    function find(item, name) {
        const found = findChild(item, name)
        verify(found, name + " exists")
        return found
    }
    function within(item, edge) {
        const box = item.mapToItem(edge, 0, 0)
        return box.x >= -0.5 && box.x + item.width <= edge.width + 0.5
    }
    function panel(props) {
        const p = createTemporaryObject(panelMaker, testCase.parent,
                                        Object.assign({ plan: flashPlan, kind: "flash", lines: lines }, props))
        verify(p)
        return p
    }

    function test_theLinesShowInFullAndTheStartWaitsForParked() {
        const p = panel({})
        compare(find(p, "operationLine_road-use").text, "Don't drive it until it ends.")
        compare(find(p, "operationLine_road-use").color, Theme.warning)
        const start = find(p, "operationStart")
        compare(start.text, "Flash this module")
        verify(!start.enabled, "not before parked is ticked")
        find(p, "operationParked").checked = true
        verify(start.enabled, "a flash asks no source")
        spy.target = p
        spy.signalName = "startChosen"
        start.clicked()
        compare(spy.count, 1)
        const ask = spy.signalArguments[0][0]
        compare(ask.kind, "flash")
        compare(ask.index, 1)
        verify(ask.parked)
        verify(ask.confirmed)
        verify(!ask.ownRestore, "no own-restore word unless ticked")
        compare(find(p, "operationOwnRestore").text, "I hold my own restore of this module")
        compare(find(p, "operationOwnRestoreNote").text, "An own restore is optional.")
        verify(!findChild(p, "operationLine_own-restore"), "core's line is the tick's own")
        find(p, "operationOwnRestore").checked = true
        start.clicked()
        verify(spy.signalArguments[1][0].ownRestore)
        verify(!ask.clearCaused, "no clear of what the run sets unless ticked")
        compare(find(p, "operationClearCaused").text, "It may fail an inspection.")
        verify(!findChild(p, "operationLine_clear-caused"), "core's line is the tick's own")
        find(p, "operationClearCaused").checked = true
        start.clicked()
        verify(spy.signalArguments[2][0].clearCaused)
        p.running = true
        p.running = false
        verify(!find(p, "operationClearCaused").checked, "a run takes the consent once")
        verify(!find(p, "operationOwnRestore").checked, "a run takes the own-restore word once")
        find(p, "operationClearCaused").checked = true
        find(p, "operationOwnRestore").checked = true
        p.plan = dumpPlan
        verify(!find(p, "operationClearCaused").checked, "another question starts unticked")
        verify(!find(p, "operationOwnRestore").checked, "another plan starts unticked")
    }

    function test_oneClickStartsOneRunEvenForADump() {
        const kernel = panel({ kind: "dump", plan: Object.assign({}, dumpPlan, { writes: true }) })
        verify(find(kernel, "operationParked").visible && !find(kernel, "operationStart").enabled)
        const p = panel({ kind: "dump" })
        find(p, "operationStart").clicked()
        verify(!find(p, "operationStart").enabled, "no second run from one click")
    }

    function test_aRecoveryTheVinsCantTieWaitsForItsTick() {
        const vin = { key: "vin-unchecked", words: "The VIN is unknown.", action: true }
        const p = panel({ kind: "recover", lines: lines.concat([vin]) })
        find(p, "operationParked").checked = true
        const start = find(p, "operationStart")
        verify(!start.enabled, "not before the car is confirmed")
        verify(!findChild(p, "operationLine_vin-unchecked"), "core's line is the tick's own")
        find(p, "operationVinUnchecked").checked = true
        spy.target = p
        spy.signalName = "startChosen"
        start.clicked()
        verify(spy.signalArguments[0][0].vinUnchecked)
        const known = panel({ kind: "recover" })
        find(known, "operationParked").checked = true
        verify(find(known, "operationStart").enabled && !find(known, "operationVinUnchecked").visible)
    }

    function test_aRestoreTakesACopyOfItsModuleOrAFile() {
        const p = panel({ kind: "restore", fileOffered: true,
                          copies: [{ name: "a.havnedump", copy: true, ecu: "0x7E8" },
                                   { name: "b.havnedump", copy: true, ecu: "0x7E0" },
                                   { name: "c.havnedump", copy: false, ecu: "0x7E8" }] })
        compare(p.sources.map(s => s.key), ["copy", "file"])
        compare(p.sources[0].name, "a.havnedump")
        find(p, "operationParked").checked = true
        compare(p.ask().image, "a.havnedump")
        compare(p.ask().kind, "restore")
        find(p, "operationSource").currentIndex = 1
        verify(!find(p, "operationStart").enabled, "no file picked yet")
        p.pickedFile = "C:/x/own.bin"
        verify(find(p, "operationStart").enabled)
        compare(p.ask().kind, "restore_file")
        compare(p.ask().image, "C:/x/own.bin")
    }

    function test_aPickedCopyHoldsWhenTheCopiesRefresh() {
        const a = { name: "a.havnedump", copy: true, ecu: "0x7E8" }
        const b = { name: "b.havnedump", copy: true, ecu: "0x7E8" }
        const c = { name: "c.havnedump", copy: true, ecu: "0x7E8" }
        const p = panel({ kind: "restore", copies: [a, b] })
        const box = find(p, "operationSource")
        box.currentIndex = 1
        box.activated(1)
        compare(p.ask().image, "b.havnedump")
        p.copies = [c, a, b]
        tryCompare(box, "currentIndex", 2)
        compare(p.ask().image, "b.havnedump", "the pick is the copy, not the row")
        p.plan = dumpPlan
        p.plan = flashPlan
        p.copies = [a, b]
        wait(0)
        compare(box.currentIndex, 0, "a new question starts at the first")
    }

    function test_aRunShowsItsProgressAndCancelInPlaceOfTheStart() {
        const p = panel({ running: true, runState: { phase: "writing", percent: 40, sectors: 8, sectorsDone: 3 } })
        verify(!find(p, "operationStart").visible)
        verify(!find(p, "operationParked").visible)
        verify(find(p, "operationCancel").visible)
        compare(find(p, "operationProgress").text, "writing · 40 % · sector 3 of 8")
        p.runState = { phase: "reading", warnings: ["the vehicle is moving (12 km/h): a dump belongs on a parked vehicle"] }
        compare(find(p, "operationWarning_0").text, "the vehicle is moving (12 km/h): a dump belongs on a parked vehicle")
        p.note = "the module's software is part-written: a cancel now would leave it so"
        verify(find(p, "operationNote").visible)
    }

    function test_theCardOffersEachPlanAndTheQuestionOpensInPlace() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [dumpPlan, flashPlan]
        const card = find(page, "ecu_0x7E8")
        verify(find(card, "opDump_copy").visible)
        verify(find(card, "opFlash_write").visible)
        verify(find(card, "opRestore_write").visible)
        verify(!find(card, "opRecover").visible)
        find(card, "opFlash_write").clicked()
        const open = find(page, "operationPanel")
        verify(open.visible)
        compare(open.kind, "flash")
        verify(!find(card, "opDump_copy").enabled, "one question at a time")
        waitForPolish(open)
        verify(within(open, page), "the question fits 320 px")
        find(open, "operationClose").clicked()
        verify(!open.visible)
    }

    function test_eachQuestionAndEachRunEndAsksAgain() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [dumpPlan, flashPlan]
        const card = find(page, "ecu_0x7E8")
        find(card, "opFlash_write").clicked()
        const open = find(page, "operationPanel")
        const parked = find(open, "operationParked")
        const battery = find(open, "operationBattery")
        const start = find(open, "operationStart")
        parked.checked = true
        battery.checked = true
        verify(start.enabled)
        find(open, "operationClose").clicked()
        find(card, "opDump_copy").clicked()
        compare(open.kind, "dump")
        verify(!parked.visible, "a dump does not ask parked")
        verify(!parked.checked, "another question asks parked again")
        verify(!battery.checked)
        verify(start.enabled, "a dump only warns when it is not parked")

        page.pickedImage = "C:/x/own.bin"
        compare(open.pickedFile, "C:/x/own.bin")
        parked.checked = true
        battery.checked = true
        verify(start.enabled)
        Bridge.operation.ended("done", "")
        verify(open.visible, "the end's words stay in place")
        compare(find(open, "operationNote").text, "Ended done")
        verify(!parked.checked, "a run's end asks parked again")
        verify(!battery.checked)
        compare(open.pickedFile, "")
    }

    function test_aHeldModuleShowsItsRecoverAndTheBand() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.held = [heldEntry]
        const card = find(page, "ecu_0x7E8")
        verify(find(card, "heldState").visible)
        find(card, "opRecover").clicked()
        compare(find(page, "operationPanel").kind, "recover")
        compare(find(find(page, "operationPanel"), "operationStart").text, "Recover this module")

        const band = createTemporaryObject(bandMaker, testCase.parent, { held: [heldEntry] })
        verify(band.shown)
        compare(find(band, "heldBandText").text,
                "A flash of ECU 0x7E8 didn't finish: recover it?")
        spy.target = band
        spy.signalName = "recoverRequested"
        find(band, "heldBandRecover").clicked()
        compare(spy.signalArguments[0][0], "0x7E8")
        waitForPolish(band)
        verify(within(find(band, "heldBandRecover"), band), "Recover fits 320 px")
        band.held = []
        verify(!band.shown)
    }

    function test_theWriteQuestionKeepsWritingByDefault() {
        const q = createTemporaryObject(questionMaker, testCase.parent, { quitting: false })
        verify(find(q, "writeKeep").focus)
        compare(find(q, "writeLeave").text, "Disconnect anyway")
        q.quitting = true
        compare(find(q, "writeLeave").text, "Quit anyway")
        spy.target = q
        spy.signalName = "keepChosen"
        find(q, "writeKeep").clicked()
        compare(spy.count, 1)
        waitForPolish(q)
        verify(within(find(q, "writeLeave"), q), "both fit 320 px")
    }

    function test_eachDisconnectAsksWhileWriting_data() {
        return [{ tag: "header", button: "disconnectButton" },
                { tag: "home", button: "homeDisconnect" },
                { tag: "settings", button: "connectButton" },
                { tag: "drive", button: "driveDisconnect" }]
    }
    function test_eachDisconnectAsksWhileWriting(row) {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => Bridge.connected, 5000)
        const button = find(main.contentItem, row.button)
        WriteGuard.writing = true
        button.clicked()
        compare(main.writeAsked, "disconnect")
        verify(find(main.contentItem, "writeQuestion").visible)
        verify(Bridge.connected, "nothing disconnected while writing")
        find(main.contentItem, "writeKeep").clicked()
        compare(main.writeAsked, "")
        verify(Bridge.connected)
        WriteGuard.writing = false
        button.clicked()
        compare(main.writeAsked, "")
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
    }

    function test_aQuitAsksWhileWriting() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => Bridge.connected, 5000)
        WriteGuard.writing = true
        main.close()
        verify(main.visible, "the window stays")
        compare(main.writeAsked, "quit")
        compare(find(main.contentItem, "writeLeave").text, "Quit anyway")
        WriteGuard.writing = false
        compare(main.writeAsked, "", "the question closes once the write ends")
        main.close()
        verify(!main.visible, "no write: the window closes")
    }
}
