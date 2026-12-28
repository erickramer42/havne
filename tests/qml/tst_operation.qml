import QtQuick
import QtTest
import App
import AppTest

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
    readonly property string heldWords: "Keep the ignition on, don't disconnect, don't start the engine."
    readonly property var heldWithWords: ({ channel: 0, ecu: "0x7E8", state: "needed", restore: false,
                                            image: "", words: heldWords })
    readonly property var candidateA: ({ channel: 0, index: 0, ecu: "0x7E8", vinKey: "ka", vinKnown: true,
                                         utc: 1700000000, pins: 2, state: "needed", restore: false,
                                         nothingErased: false, sectors: 8, sectorsWritten: 3, image: "", words: "", journal: "ja",
                                         part: "PART-1", hardware: "HW-2", ecuName: "Engine", file: "tune.bin" })
    readonly property var candidateB: ({ channel: 0, index: 1, ecu: "0x7E8", vinKey: "", vinKnown: false,
                                         utc: 1700086400, pins: 2, state: "needed", restore: false,
                                         nothingErased: true, sectors: 8, sectorsWritten: 0, image: "", words: "", journal: "jb" })
    readonly property var book: ({ salt: "s", list: [{ id: "a", label: "Bench car", vinKey: "ka" }] })
    readonly property var lines: [
        { key: "power-read", words: "Keep the battery charged.", action: true },
        { key: "own-restore", words: "An own restore is optional.", action: true },
        { key: "blurb-write", words: "Writing a module is at your own risk.", action: false }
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
        WriteGuard.heldForTesting = false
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
        compare(find(p, "operationLine_power-read").color, Theme.warning)
        const blurb = find(p, "operationLine_blurb-write")
        compare(blurb.text, "Writing a module is at your own risk.")
        verify(blurb.visible, "every line shows, none behind a tap")
        compare(blurb.color, Theme.text)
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
        verify(!findChild(p, "operationClearCaused"), "the write's confirm is the clear's word: no tick")
        p.running = true
        p.running = false
        verify(!find(p, "operationOwnRestore").checked, "a run takes the own-restore word once")
        find(p, "operationOwnRestore").checked = true
        p.plan = dumpPlan
        verify(!find(p, "operationOwnRestore").checked, "another plan starts unticked")
    }

    function test_oneClickStartsOneRunEvenForADump() {
        const kernel = panel({ kind: "dump", plan: Object.assign({}, dumpPlan, { writes: true }) })
        verify(find(kernel, "operationParked").visible && !find(kernel, "operationStart").enabled)
        const p = panel({ kind: "dump" })
        find(p, "operationStart").clicked()
        verify(!find(p, "operationStart").enabled, "no second run from one click")
    }

    function test_aFlashTakesThePlansImageOrAFileOfYourOwn() {
        const fileLines = [{ key: "own-file", words: "The image is your own file.", action: true }]
        const p = panel({ fileLines: fileLines,
                          copies: [{ name: "a.havnedump", copy: true, ecu: "0x7E8" }] })
        compare(p.sources.map(s => s.key), ["plan", "file"], "a flash takes no copy")
        const box = find(p, "operationSource")
        compare(box.displayText, "The plan's image")
        find(p, "operationParked").checked = true
        verify(find(p, "operationStart").enabled, "the plan's image needs no pick")
        compare(p.ask().kind, "flash")
        box.currentIndex = 1
        box.activated(1)
        verify(!find(p, "operationStart").enabled, "no file picked yet")
        p.pickedFile = "C:/x/tune.bin"
        verify(!find(p, "operationStart").enabled, "not before the pick's SHA-256 is read")
        p.pickedSha = "ab".repeat(32)
        verify(find(p, "operationStart").enabled)
        verify(find(p, "operationFile").text.endsWith("SHA-256 " + "ab".repeat(32)))
        compare(p.ask().kind, "flash_file")
        compare(p.ask().image, "C:/x/tune.bin")
        compare(p.ask().sha256, "ab".repeat(32), "the hash read at the pick goes to core")
        verify(find(p, "operationLine_own-file").visible, "core's own-file line shows")
        verify(!find(p, "operationOwnRestore").visible, "the journal names the one file")

        const only = panel({ fileLines: fileLines,
                             plan: Object.assign({}, flashPlan, { restoreOnly: true }) })
        compare(only.sources.map(s => s.key), ["file"])
        find(only, "operationParked").checked = true
        verify(!find(only, "operationStart").enabled, "a plan with no image waits for a file")
        const phone = panel({ fileOffered: false })
        verify(!find(phone, "operationSource").visible, "no file pick where none is offered")
    }

    function test_aRestoreTakesACopyOfItsModuleOrAFile() {
        const p = panel({ kind: "restore", fileOffered: true,
                          lines: [{ key: "no-undo", words: "A saved copy's words.", action: false }],
                          fileLines: [{ key: "own-file", words: "The image is your own file.", action: true }],
                          copies: [{ name: "a.havnedump", copy: true, ecu: "0x7E8" },
                                   { name: "b.havnedump", copy: true, ecu: "0x7E0" },
                                   { name: "c.havnedump", copy: false, ecu: "0x7E8" }] })
        compare(p.sources.map(s => s.key), ["copy", "file"])
        compare(p.sources[0].name, "a.havnedump")
        find(p, "operationParked").checked = true
        const box = find(p, "operationSource")
        compare(box.currentIndex, -1, "the box opens with no row")
        verify(!find(p, "operationStart").enabled, "no pick, no ask")
        box.currentIndex = 0
        verify(!find(p, "operationStart").enabled, "a row showing is not a pick")
        box.activated(0)
        verify(find(p, "operationStart").enabled)
        verify(find(p, "operationLine_no-undo").visible, "a saved copy shows the copy's lines")
        verify(findChild(p, "operationLine_own-file") === null)
        p.pickedFile = "C:/x/own.bin"
        box.currentIndex = 1
        verify(find(p, "operationLine_own-file").visible, "a file shows the raw image's lines, its own-file line too")
        verify(findChild(p, "operationLine_no-undo") === null)
        verify(!p.sourceReady, "the row showing must be the row picked")
        box.currentIndex = 0
        p.pickedFile = ""
        compare(p.ask().image, "a.havnedump")
        compare(p.ask().kind, "restore")
        box.currentIndex = 1
        box.activated(1)
        verify(!find(p, "operationStart").enabled, "no file picked yet")
        p.pickedFile = "C:/x/own.bin"
        p.pickedSha = "cd".repeat(32)
        verify(find(p, "operationStart").enabled)
        compare(p.ask().kind, "restore_file")
        compare(p.ask().sha256, "cd".repeat(32))
        compare(p.ask().image, "C:/x/own.bin")
    }

    function test_aRestoreOnlyPlansRecoveryTakesACopyOrAFileAndNothingIsPreselected() {
        const copies = [{ name: "a.havnedump", copy: true, ecu: "0x7E8" }]
        const plain = panel({ kind: "recover", copies: copies })
        verify(!find(plain, "operationSource").visible, "a plan with an image recovers from its journal")
        const p = panel({ kind: "recover", fileOffered: true, copies: copies,
                          plan: Object.assign({}, flashPlan, { restoreOnly: true }) })
        verify(find(p, "operationSource").visible)
        compare(p.sources.map(s => s.key), ["copy", "file"])
        compare(find(p, "operationSource").currentIndex, -1, "no source is preselected")
        verify(!p.sourceReady)
        const box = find(p, "operationSource")
        box.currentIndex = 0
        verify(!p.sourceReady, "a row showing is not a pick")
        box.activated(0)
        verify(p.sourceReady)
        compare(p.ask().kind, "recover")
        compare(p.ask().image, "a.havnedump")
        verify(p.ask().raw !== true)
        box.currentIndex = 1
        box.activated(1)
        p.pickedFile = "C:/x/own.bin"
        compare(p.ask().kind, "recover")
        compare(p.ask().image, "C:/x/own.bin")
        compare(p.ask().raw, true)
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
        compare(box.currentIndex, -1, "a new question starts with no pick")
        box.currentIndex = 1
        box.activated(1)
        p.copies = [a]
        wait(0)
        compare(box.currentIndex, -1, "a pick that leaves the model is cleared")
        verify(!p.sourceReady, "the deleted copy is not asked again")
    }

    function test_aRunShowsItsProgressAndCancelInPlaceOfTheStart() {
        const p = panel({ running: true, runState: { phase: "unlocking", percent: 5 } })
        verify(!find(p, "operationStart").visible)
        verify(!find(p, "operationParked").visible)
        verify(find(p, "operationCancel").visible, "a flash offers Cancel until its first erase")
        verify(find(p, "operationCancelClean").visible)
        verify(!find(p, "operationNoInterrupt").visible)
        p.runState = { phase: "erasing", pastFloor: true }
        verify(!find(p, "operationCancel").visible, "the first erase hides it")
        verify(!find(p, "operationCancelClean").visible)
        verify(find(p, "operationNoInterrupt").visible)
        compare(find(p, "operationNoInterrupt").text, "Don't interrupt: this takes a while")
        p.runState = { phase: "leaving", percent: 100 }
        verify(!find(p, "operationCancel").visible, "once the erase was sent, leaving offers no Cancel")
        verify(!find(p, "operationCancelClean").visible, "nor the line that promises a clean stop")
        p.running = false
        p.running = true
        p.runState = { phase: "unlocking" }
        verify(find(p, "operationCancel").visible)
        p.pastFloor = true
        verify(!find(p, "operationCancel").visible, "a refused cancel hides it")
        p.runState = { phase: "writing", percent: 40, sectors: 8, sectorsDone: 3, pastFloor: true }
        compare(find(p, "operationProgress").text, "Writing · 40 % · sector 3 of 8")
        p.runState = { phase: "reading", warnings: ["the vehicle is moving (12 km/h): a dump belongs on a parked vehicle"] }
        compare(find(p, "operationWarning_0").text, "The vehicle is moving (12 km/h): a dump belongs on a parked vehicle")
        p.note = "the module's software is part-written: a cancel now would leave it so"
        verify(find(p, "operationNote").visible)
    }

    function test_theProgressSaysEachPhaseInPlainWords() {
        const p = panel({ running: true, kind: "flash", plan: flashPlan })
        const words = { ignition_off: "Waiting for the ignition to go off", leaving: "Closing the session",
                        unlocking: "Unlocking the module", verifying: "Checking what was written" }
        for (const k in words) {
            p.runState = { phase: k, percent: 100 }
            compare(find(p, "operationProgress").text, words[k] + " · 100 %")
        }
        p.runState = { phase: "ignition_off", warnings: ["a warning"] }
        const prompt = find(p, "operationIgnitionPrompt")
        verify(prompt.visible)
        const warn = find(p, "operationWarning_0")
        tryVerify(() => prompt.y + prompt.height <= warn.mapToItem(p, 0, 0).y, 2000, "the prompt sits above the warnings")
    }

    function test_aWarningAboutParkingShowsOnlyWhereTheBoxExists() {
        const w = ["the vehicle was not said to be parked: park it, ignition on, engine off by the key", "the battery is low"]
        const d = panel({ kind: "dump", plan: dumpPlan, running: true, runState: { phase: "reading", warnings: w } })
        compare(find(d, "operationWarning_0").text, "The battery is low")
        verify(findChild(d, "operationWarning_1") === null)
        const f = panel({ kind: "flash", plan: flashPlan, running: true, runState: { phase: "reading", warnings: w } })
        compare(find(f, "operationWarning_0").text.indexOf("The vehicle was not said"), 0)
    }

    function test_aCopyIsNamedByItsDateAndPlan() {
        const a = { name: "20231114-7e0-abcdef.havnedump", copy: true, ecu: "0x7E8", utc: 1700000000 }
        const p = panel({ kind: "restore", plan: flashPlan, copies: [a] })
        compare(find(p, "operationSource").model[0], "2023-11-14 22:13:20 UTC · Write the calibration")
    }

    function test_theEndNoteSaysWhatHappenedInPlainWords() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(page.endNote("saved", ""), "The copy was saved")
        compare(page.endNote("written", ""), "The write finished")
        compare(page.endNote("no_answer", "a read failed: no reply"), "The module didn't answer. A read failed: no reply")
        page.canceledAtIgnition = true
        compare(page.endNote("written", ""),
                "The write finished. The ignition-off step was canceled, so the codes were not cleared")
    }

    function test_theCopyVersionWarningReadsAsASentenceAndGoesWhenTheRunEnds() {
        const p = panel({ running: true, runState: { phase: "reading", warnings: ["the copy was made by another version of the plugin: check that its plan still fits"] } })
        compare(find(p, "operationWarning_0").text, "The copy was made by another version of the plugin: check that its plan still fits")
        p.running = false
        verify(findChild(p, "operationWarning_0") === null, "a warning clears with its run")
    }

    function test_theWarningsScrollBelowTheRunsProgressAndCancel() {
        const w = []
        for (let i = 0; i < 12; ++i)
            w.push("warning number " + i + " that is long enough to wrap onto more than one line of the panel")
        const p = panel({ running: true, runState: { phase: "unlocking", percent: 5, warnings: w } })
        const box = find(p, "operationWarningsBox")
        waitForPolish(p)
        verify(box.height <= 4 * Theme.touchTarget + 1, "the wall is capped")
        tryVerify(() => box.contentHeight > box.height, 2000, "and scrolls")
        verify(find(p, "operationCancel").mapToItem(p, 0, 0).y < box.mapToItem(p, 0, 0).y, "Cancel sits above the warnings")
        verify(find(p, "operationProgress").y < box.y)
    }

    function test_aFinishedRunHidesItsQuestion() {
        const p = panel({ kind: "flash", plan: flashPlan })
        verify(find(p, "operationStart").visible)
        p.done = true
        verify(!find(p, "operationStart").visible)
        verify(!find(p, "operationParked").visible)
        verify(findChild(p, "operationLine_blurb-write") === null)
        verify(find(p, "operationClose").visible)
    }

    function test_aDumpRunKeepsItsCancel() {
        const p = panel({ plan: dumpPlan, kind: "dump", running: true, runState: { phase: "reading" } })
        verify(find(p, "operationCancel").visible)
        verify(!find(p, "operationNoInterrupt").visible)
        p.kind = "restore"
        p.plan = flashPlan
        verify(find(p, "operationCancel").visible, "a restore offers Cancel before the erase")
        p.kind = "recover"
        verify(find(p, "operationCancel").visible, "a recover offers Cancel before the erase")
        p.pastFloor = true
        verify(!find(p, "operationCancel").visible, "a recover past the floor hides Cancel")
        verify(find(p, "operationNoInterrupt").visible)
        verify(!find(p, "operationWriteWhole").visible)
        p.runState = { phase: "ignition_off", pastFloor: true, sectorsWhole: true }
        verify(find(p, "operationIgnitionCancel").visible, "the ignition-off prompt offers Cancel beside it, past the floor too")
        verify(!find(p, "operationCancel").visible, "one Cancel at a time")
        verify(find(p, "operationWriteWhole").visible)
        compare(find(p, "operationWriteWhole").text, "The write is whole. Canceling now to close is safe.")
        p.runState = { phase: "ignition_off", pastFloor: true, sectorsWhole: false }
        verify(find(p, "operationWriteWhole").text.startsWith("The write did not finish"), "a cut write isn't called whole")
        p.running = false
        p.running = true
        p.runState = { phase: "ignition_off", sectorsWhole: false }
        compare(find(p, "operationWriteWhole").text, "Nothing was written to the module. Canceling now to close is safe.")
        p.pastFloor = true
        verify(!find(p, "operationNoInterrupt").visible)
        spy.target = p
        spy.signalName = "cancelChosen"
        spy.clear()
        find(p, "operationIgnitionCancel").clicked()
        compare(spy.count, 1, "the same cancel call")
        p.runState = { phase: "writing" }
        verify(!find(p, "operationCancel").visible, "Cancel goes again after the prompt phase")
        p.running = false
        p.running = true
        verify(find(p, "operationCancel").visible, "a new run starts before its floor")
        p.runState = {}
        p.kind = "dump"
        p.plan = Object.assign({}, dumpPlan, { writes: true })
        verify(find(p, "operationCancel").visible, "a kernel-assisted dump keeps Cancel")
    }

    function test_theCardOffersEachPlanAndTheQuestionOpensInPlace() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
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
        compare(Harness.connectNow("mock://demo"), "")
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
        compare(find(open, "operationNote").text, "Done")
        verify(!parked.checked, "a run's end asks parked again")
        verify(!battery.checked)
        compare(open.pickedFile, "")
    }

    function test_aHeldModuleShowsItsRecoverAndTheBand() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        const card = find(page, "ecu_0x7E8")
        find(card, "opFlash_write").clicked()
        page.held = [heldEntry]
        Bridge.operation.ended("recovery_needed", "keep the ignition on: recover now")
        const open = find(page, "operationPanel")
        compare(open.kind, "recover", "a held end offers the recovery alone")
        compare(find(open, "operationNote").text, "Recovery is needed. Keep the ignition on: recover now")
        find(open, "operationClose").clicked()
        verify(find(card, "opRecover").visible)
        verify(findChild(card, "heldState") === null, "the band says it once")
        page.held = [heldEntry]
        verify(find(card, "opFlash_write").visible, "a flash over the journal runs as its recovery")
        verify(!find(card, "opRestore_write").visible, "no restore or copy while held")
        page.held = [Object.assign({}, heldEntry, { state: "unreadable" })]
        verify(!find(card, "opFlash_write").visible, "a journal that doesn't read refuses a flash")
        page.held = [heldEntry]
        find(card, "opFlash_write").clicked()
        compare(open.kind, "flash")
        verify(find(open, "recoveryChecklist").visible, "a flash over the held module asks the recovery's power")
        verify(!find(open, "operationParked").visible)
        verify(!find(open, "operationStart").enabled)
        find(open, "operationClose").clicked()
        find(card, "opRecover").clicked()
        compare(open.kind, "recover")
        compare(find(open, "operationStart").text, "Recover this module")
        find(open, "operationClose").clicked()
        page.held = [Object.assign({}, heldEntry, { sameCar: true })]
        find(card, "opFlash_write").clicked()
        verify(open.sameCarAsked, "a flash over a flagged journal asks the car")
        verify(find(open, "recoverSameCarWhy").text.indexOf("No flashes it") >= 0)
        find(open, "operationClose").clicked()
        find(card, "opRecover").clicked()
        verify(open.sameCarAsked, "a recover asks on a plan not overwrite-safe too (one rule for every plan)")
        compare(find(open, "recoverSameCarTitle").text, "Is this the car the flash began on?")
        verify(find(open, "recoverSameCarWhy").text.indexOf("No recovers it only where its bootloader answers an id the journal holds") >= 0)
        find(open, "operationClose").clicked()
        page.plans = [Object.assign({}, flashPlan, { overwriteSafe: true })]
        const safeCard = find(page, "ecu_0x7E8")
        find(safeCard, "opFlash_write").clicked()
        verify(open.sameCarAsked, "a flash asks on any plan")
        find(open, "operationClose").clicked()
        find(safeCard, "opRecover").clicked()
        verify(open.sameCarAsked, "a recover asks where the plan is overwrite-safe")
        verify(find(open, "recoverSameCarWhy").text.indexOf("may not place it") >= 0)
        find(open, "operationClose").clicked()
        page.plans = [flashPlan]
        page.held = [heldEntry]
        find(find(page, "ecu_0x7E8"), "opRecover").clicked()
        verify(!open.sameCarAsked, "a journal not flagged asks nothing")

        const band = createTemporaryObject(bandMaker, testCase.parent, { held: [heldEntry] })
        verify(band.shown)
        compare(find(band, "heldBandText").text,
                "A flash of ECU 0x7E8 didn't finish: recover it.")
        spy.target = band
        spy.signalName = "recoverRequested"
        band.held = [heldWithWords]
        compare(find(band, "heldBandText").text,
                "A flash of ECU 0x7E8 didn't finish: keep the ignition on, don't disconnect, don't start the engine.")
        band.held = [heldWithWords, Object.assign({}, heldWithWords, { ecu: "0x7E0" }),
                     Object.assign({}, heldWithWords, { ecu: "0x7E1", words: "Second words." })]
        band.held = [Object.assign({}, heldWithWords, { words: "a flash of this module didn't finish: keep the ignition on." })]
        compare(find(band, "heldBandText").text,
                "A flash of ECU 0x7E8 didn't finish: keep the ignition on.")
        band.held = [heldWithWords, Object.assign({}, heldWithWords, { ecu: "0x7E0" }),
                     Object.assign({}, heldWithWords, { ecu: "0x7E1", words: "Second words." })]
        compare(find(band, "heldBandText").text,
                "Flashes of 3 modules didn't finish: keep the ignition on, don't disconnect, don't start the engine. Second words.")
        band.held = [heldEntry]
        find(band, "heldBandRecover").clicked()
        compare(spy.signalArguments[0][0], "0x7E8")
        waitForPolish(band)
        verify(within(find(band, "heldBandRecover"), band), "Recover fits 320 px")
        band.held = []
        verify(!band.shown)
    }

    function recoverPanel(props) {
        return panel(Object.assign({ kind: "recover", plan: flashPlan, vehicles: book }, props))
    }
    function tickPower(p, names) {
        for (const n of names)
            find(p, n).checked = true
    }
    readonly property var powerBoxes: ["recoverKeyOn"]

    function test_aRecoveryAsksKeyOnAndWarnsWithoutACharger() {
        const p = recoverPanel({})
        const start = find(p, "operationStart")
        verify(!find(p, "operationParked").visible, "the checklist replaces the single tick")
        compare(find(p, "recoverCharger").text, "A battery charger of 10 to 12 A is connected and on")
        compare(find(p, "recoverKeyOn").text, "The key is ON and the engine is off")
        verify(find(p, "recoverDontUnplug").text.indexOf("don't pull a fuse") >= 0)
        verify(find(p, "recoverDontUnplug").text.indexOf("Don't unplug") >= 0)
        verify(!start.enabled, "not before the key is on")
        verify(find(p, "recoverChargerWarning").visible)
        find(p, "recoverKeyOn").checked = true
        verify(start.enabled, "the charger is a warning, not a tick the start needs")
        spy.target = p
        spy.signalName = "startChosen"
        start.clicked()
        compare(spy.count, 1)
        const ask = spy.signalArguments[0][0]
        compare(ask.kind, "recover")
        verify(ask.parked && !ask.battery && ask.confirmed)
        compare(ask.candidate, -1, "a car with a VIN names no candidate")
        p.clearAnswers()
        verify(!find(p, "recoverKeyOn").checked, "every run asks again")
    }

    function test_aRecoveryWithNoVinMakesThePersonPickTheJournal() {
        const p = recoverPanel({ candidates: [candidateB, candidateA] })
        const start = find(p, "operationStart")
        tickPower(p, powerBoxes)
        verify(find(p, "recoveryPick").visible)
        compare(find(p, "recoverPickTitle").text, "Is this the car connected now?")
        const why = find(p, "recoverPickWhy").text
        verify(why.indexOf("compare with the module's label") >= 0, why)
        verify(why.indexOf("differs from the journal's stops the recovery before anything is erased") >= 0, why)
        verify(!find(p, "recoverCandidate_0").checked && !find(p, "recoverCandidate_1").checked, "nothing preselected")
        verify(!start.enabled, "no start without a pick")
        verify(!find(p, "recoverySameCar").visible, "the car question follows the pick")
        compare(find(p, "recoverCandidate_0").text.indexOf("A car whose VIN wasn't recorded"), 0)
        verify(find(p, "recoverCandidate_1").text.indexOf("Bench car") === 0, find(p, "recoverCandidate_1").text)
        verify(find(p, "recoverCandidate_1").text.indexOf("3 of 8 sectors written") > 0)
        find(p, "recoverCandidate_1").clicked()
        verify(find(p, "recoverCandidate_1").checked && !find(p, "recoverCandidate_0").checked)
        find(p, "recoverCandidate_1").toggle()
        find(p, "recoverCandidate_1").toggled()
        verify(find(p, "recoverCandidate_1").checked, "a second tap keeps the pick")
        verify(find(p, "recoverySameCar").visible, "a pick asks the car (E4, E4c)")
        compare(find(p, "recoverSameCarTitle").text, "Is this the car the flash began on?")
        const shown = find(p, "recoverSameCarWhy").text
        for (const w of ["Bench car", "part " + candidateA.part, "hardware " + candidateA.hardware,
                         "ECU " + candidateA.ecuName, "file " + candidateA.file,
                         "Compare them with the label on the module", "No sends nothing"])
            verify(shown.indexOf(w) >= 0, w + ": " + shown)
        verify(!find(p, "recoverSameCar_0").checked && !find(p, "recoverSameCar_1").checked, "nothing preselected")
        verify(!start.enabled, "no start before the car is answered")
        find(p, "recoverSameCar_1").clicked()
        verify(!start.enabled, "a No sends nothing")
        find(p, "recoverSameCar_0").clicked()
        verify(start.enabled)
        spy.target = p
        spy.signalName = "startChosen"
        start.clicked()
        compare(spy.signalArguments[0][0].candidate, candidateA.index, "the pick maps to the candidate's own index")
        verify(spy.signalArguments[0][0].sameCar, "the yes confirms the car")
        find(p, "recoverCandidate_0").clicked()
        verify(!find(p, "recoverSameCar_0").checked, "another pick asks again")
        p.candidates = [candidateA]
        verify(!find(p, "recoverCandidate_0").checked, "a changed list drops the pick")
    }

    function test_anUnreadVinsJournalAsksWhetherThisIsTheCar() {
        const p = recoverPanel({ sameCarAsked: true })
        const start = find(p, "operationStart")
        tickPower(p, powerBoxes)
        verify(find(p, "recoverySameCar").visible)
        verify(!find(p, "recoveryPick").visible, "no candidate to pick")
        compare(find(p, "recoverSameCarTitle").text, "Is this the car the flash began on?")
        verify(find(p, "recoverSameCarWhy").text.indexOf("say yes only if this is the car the flash began on") >= 0)
        verify(!find(p, "recoverSameCar_0").checked && !find(p, "recoverSameCar_1").checked, "nothing preselected")
        verify(!start.enabled, "no start without an answer")
        spy.target = p
        spy.signalName = "startChosen"
        spy.clear()
        find(p, "recoverSameCar_1").clicked()
        verify(start.enabled)
        start.clicked()
        compare(spy.signalArguments[0][0].sameCar, false, "no confirm on a no")
        p.clearAnswers()
        verify(!find(p, "recoverSameCar_1").checked, "every run asks again")
        tickPower(p, powerBoxes)
        find(p, "recoverSameCar_0").clicked()
        start.clicked()
        compare(spy.signalArguments[1][0].sameCar, true, "the yes confirms the car")
        p.sameCarAsked = false
        verify(!find(p, "recoverySameCar").visible)
    }

    function test_aFlashOverAnUnreadVinsJournalAsksTheSameQuestion() {
        const p = panel({ kind: "flash", plan: flashPlan, vehicles: book, overHeld: true, sameCarAsked: true })
        const start = find(p, "operationStart")
        tickPower(p, powerBoxes)
        verify(find(p, "recoverySameCar").visible)
        const why = find(p, "recoverSameCarWhy").text
        verify(why.indexOf("No flashes it only where the module answers its own ids") >= 0, why)
        verify(!find(p, "recoverSameCar_0").checked && !find(p, "recoverSameCar_1").checked, "nothing preselected")
        verify(!start.enabled, "no start without an answer")
        spy.target = p
        spy.signalName = "startChosen"
        spy.clear()
        find(p, "recoverSameCar_0").clicked()
        verify(start.enabled)
        start.clicked()
        compare(spy.signalArguments[0][0].sameCar, true, "the yes confirms the car")
        p.plan = Object.assign({}, flashPlan)
        verify(!find(p, "recoverSameCar_0").checked, "another plan asks again")
        p.overHeld = false
        verify(!find(p, "recoverySameCar").visible, "a flash over nothing held isn't asked")
    }

    function test_aBootloaderThatStaysSilentGetsARetryThenABenchPackage() {
        const p = recoverPanel({ noAnswers: 0 })
        verify(!find(p, "recoveryRetry").visible)
        p.noAnswers = 1
        verify(find(p, "recoveryRetry").visible)
        compare(find(p, "operationStart").text, "Recover again")
        compare(find(p, "recoverRetryStep_0").text, "1. Turn the key OFF.")
        compare(find(p, "recoverRetryStep_1").text, "2. Press Recover.")
        compare(find(p, "recoverRetryStep_2").text, "3. Turn the key ON within a few seconds.")
        verify(!find(p, "recoverBenchExport").visible, "one failure offers the retry alone")
        p.noAnswers = 2
        verify(!findChild(p, "recoverRetryStep_0"), "the retry steps give way to the bench package")
        verify(find(p, "recoverBenchExport").visible)
        verify(find(p, "recoverBenchWords").text.indexOf("bench tool") >= 0)
        verify(find(p, "recoverBenchWords").text.indexOf("journal and its backup image") >= 0)
        spy.target = p
        spy.signalName = "benchExportChosen"
        find(p, "recoverBenchExport").clicked()
        compare(spy.count, 1)
    }

    function test_aJournalOfAnotherPluginNamesItsWayOut() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.recoverOpen("0x7E8")
        verify(page.operating !== null)
        const cause = "the flash was begun by another plugin: recover the module with the plugin that began it"
        Bridge.operation.started(false, cause)
        verify(page.operationNote.indexOf(cause) === 0, "core's words stay the cause")
        verify(page.operationNote.indexOf("Import the plugin that began this journal") > 0, page.operationNote)
        const plan = "the flash was begun by another plan: recover the module with the plan that began it"
        Bridge.operation.started(false, plan)
        verify(page.operationNote.indexOf("Recover from the plan that began this journal") > 0, page.operationNote)
        Bridge.operation.started(false, "no module answered")
        compare(page.operationNote, "no module answered")
    }

    readonly property string printA: "ab".repeat(32)
    readonly property string printB: "cd".repeat(32)
    function recoverUnderB(journalPrints, candidates) {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan, Object.assign({}, flashPlan, { index: 2, id: "write2", title: "Write the second" })]
        page.sessionPlugin = { fingerprint: printB, name: "Plugin B" }
        page.journals = journalPrints.map((p, i) => ({ name: "j" + i, ecu: "0x7E8", vinKey: "", vinKnown: false, fingerprint: p }))
        page.candidates = candidates ?? []
        page.recoverOpen("0x7E8")
        verify(page.operating !== null, "Recover opens in place")
        page.namedPlugins = [{ fingerprint: printA, name: "Talker", installed: true }]
        return page
    }

    function test_aRecoveryUnderAnotherPluginRefusesAtOnceNamingTheJournalsPlugin() {
        const page = recoverUnderB([printA])
        const open = find(page, "operationPanel")
        compare(find(open, "operationTitle").text, "Recover ECU 0x7E8", "never as the session plugin's plan")
        compare(find(open, "operationRefusal").text,
                "This flash was begun by Talker, and this session runs Plugin B. Pick Talker for this vehicle (Settings, Signals), connect again, then Recover again.")
        verify(!find(open, "operationStart").visible, "no Start under another plugin")
        verify(!find(open, "recoveryChecklist").visible, "nothing asked for a run that can't start")
        verify(find(open, "operationClose").visible)
        page.operationStart({ index: 1, kind: "recover", parked: true, battery: true, confirmed: true, candidate: -1 })
        compare(page.operationNote, "", "the start never reaches the bridge")
        page.namedPlugins = [{ fingerprint: printA, name: "Talker", installed: false }]
        compare(find(open, "operationRefusal").text,
                "This flash was begun by Talker, which isn't installed. Import it (Settings, Signals), connect with it, then Recover again.")
        page.namedPlugins = []
        verify(find(open, "operationRefusal").text.indexOf("a plugin with fingerprint ABAB ABAB ABAB ABAB,") > 0,
               find(open, "operationRefusal").text)
        page.journals = page.journals.concat([{ name: "jb", ecu: "0x7E8", vinKey: "", vinKnown: false, fingerprint: printB }])
        compare(find(open, "operationRefusal").text, "", "a journal of this plugin may be the one: core judges it")
        verify(find(open, "operationStart").visible)
    }

    function test_aRecoveryOpensAsTheJournalsOwnPlan() {
        const page = recoverUnderB([printB])
        compare(page.operating.plan.index, 1, "no plan named: the module's first flash plan")
        page.operating = null
        page.held = [Object.assign({}, heldEntry, { operation: 2 })]
        page.recoverOpen("0x7E8")
        compare(page.operating.plan.index, 2, "the plan the journal names")
        compare(find(find(page, "operationPanel"), "operationRefusal").text, "")
    }

    function test_aPickedJournalOfAnotherPluginOffersNoStart() {
        const page = recoverUnderB([], [Object.assign({}, candidateA, { fingerprint: printA }),
                                        Object.assign({}, candidateB, { fingerprint: printB })])
        const open = find(page, "operationPanel")
        tickPower(open, powerBoxes)
        compare(find(open, "operationRefusal").text, "")
        find(open, "recoverCandidate_0").clicked()
        verify(find(open, "operationRefusal").text.indexOf("This flash was begun by Talker") === 0,
               find(open, "operationRefusal").text)
        verify(!find(open, "operationStart").visible, "no Start for the other plugin's journal")
        find(open, "recoverCandidate_1").clicked()
        compare(find(open, "operationRefusal").text, "")
        verify(find(open, "operationStart").visible && !find(open, "operationStart").enabled, "the car is asked first")
        find(open, "recoverSameCar_0").clicked()
        verify(find(open, "operationStart").visible && find(open, "operationStart").enabled)
        page.candidates = [Object.assign({}, candidateA, { fingerprint: printA })]
        verify(find(open, "operationRefusal").text.indexOf("This flash was begun by Talker") === 0,
               "every journal another plugin's: refused before any pick")
        verify(!find(open, "recoveryPick").visible)
    }

    function test_theRecoveryEndsAreWorded() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.recoverOpen("0x7E8")
        verify(page.operating !== null)
        Bridge.operation.ended("identity_unmatched", "the bootloader's id 0042 isn't the journal's")
        verify(page.operationNote.indexOf("nothing was erased or written") >= 0, page.operationNote)
        verify(page.operationNote.indexOf("0042") >= 0, page.operationNote)
        verify(page.operationNote.indexOf("identity_unmatched") < 0, "never the raw code")
        compare(page.recoverNoAnswers, 0)
        Bridge.operation.ended("no_answer", "")
        Bridge.operation.ended("no_answer", "")
        compare(page.recoverNoAnswers, 2)
        compare(page.operationNote, "The module's bootloader didn't answer.")
        Bridge.operation.ended("recovered", "")
        compare(page.recoverNoAnswers, 0)
    }

    function test_theUnansweredRecoveryCountEndsWithTheSession() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.recoverOpen("0x7E8")
        Bridge.operation.ended("no_answer", "")
        Bridge.operation.ended("no_answer", "")
        compare(page.recoverNoAnswers, 2)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting && !Bridge.connected, 5000, "no session")
        compare(page.recoverNoAnswers, 0)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.recoverOpen("0x7E8")
        compare(page.recoverNoAnswers, 0)
        verify(!find(page, "recoveryRetry").visible)
    }

    function test_theBenchPackageIsTheJournalOfTheModuleOrThePickedCandidate() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => findChild(page, "ecu_0x7E8") !== null, 10000)
        page.plans = [flashPlan]
        page.recoverOpen("0x7E8")
        compare(page.benchName(), "", "no journal listed")
        page.journals = [{ name: "j1", ecu: "0x7E8", vinKey: "" }, { name: "j9", ecu: "0x7E9", vinKey: "" }]
        compare(page.benchName(), "j1", "the module's one journal")
        page.journals = [{ name: "j1", ecu: "0x7E8", vinKey: "" }, { name: "j2", ecu: "0x7E8", vinKey: "" }]
        compare(page.benchName(), "", "two journals of a module: no guess")
        page.candidates = [candidateA, candidateB]
        compare(page.benchName(), "", "candidates need the person's pick first")
        const panelItem = find(page, "operationPanel")
        find(panelItem, "recoverCandidate_1").clicked()
        compare(page.benchName(), "jb")
        compare(find(panelItem, "recoverBenchExport").enabled, true)
    }

    function test_theBandOffersRecoveryWhenOnlyCandidatesAreFound() {
        const band = createTemporaryObject(bandMaker, testCase.parent, { held: [], candidates: [candidateA] })
        verify(band.shown)
        verify(find(band, "heldBandText").text.indexOf("VIN can't be read") >= 0)
        spy.target = band
        spy.signalName = "recoverRequested"
        find(band, "heldBandRecover").clicked()
        compare(spy.signalArguments[0][0], "0x7E8")
        band.candidates = []
        verify(!band.shown)
    }

    function test_theWriteNoticeOffersNoWayToLeave() {
        const q = createTemporaryObject(questionMaker, testCase.parent, { quitting: false })
        verify(find(q, "writeKeep").focus)
        verify(find(q, "writeQuestionText").text.indexOf("Disconnect once it has ended") >= 0)
        q.quitting = true
        verify(find(q, "writeQuestionText").text.indexOf("Quit once it has ended") >= 0)
        compare(findChild(q, "writeLeave"), null, "no way to leave past the first erase")
        spy.target = q
        spy.signalName = "keepChosen"
        find(q, "writeKeep").clicked()
        compare(spy.count, 1)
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
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => Bridge.connected, 5000)
        const button = find(main.contentItem, row.button)
        WriteGuard.heldForTesting = true
        button.clicked()
        compare(main.writeAsked, "disconnect")
        verify(find(main.contentItem, "writeQuestion").visible)
        verify(Bridge.connected, "nothing disconnected while writing")
        find(main.contentItem, "writeKeep").clicked()
        compare(main.writeAsked, "")
        verify(Bridge.connected)
        WriteGuard.heldForTesting = false
        WriteGuard.writing = true
        button.clicked()
        compare(main.writeAsked, "", "core is asked, not the last poll")
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        WriteGuard.writing = false
    }

    function test_aQuitAsksWhileWriting() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => Bridge.connected, 5000)
        WriteGuard.heldForTesting = true
        main.close()
        verify(main.visible, "the window stays")
        compare(main.writeAsked, "quit")
        main.close()
        verify(main.visible, "a second close is held too")
        WriteGuard.heldForTesting = false
        WriteGuard.writing = true
        WriteGuard.writing = false
        compare(main.writeAsked, "", "the notice closes once the write ends")
        main.close()
        verify(!main.visible, "no write: the window closes")
    }
}
