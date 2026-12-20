
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "Unlock"
    when: windowShown
    width: 900
    height: 1600

    function entry(over) {
        return Object.assign({
            channel: 0, ecu: "ecm", rx: 0x7E8, state: "talking", unlock: "none",
            level: 0, nrc: 0, failed: 0, delayLeftMs: 0, delayEndsMs: 0, kept: true,
            levels: [{ level: 1, delayMs: 10000 }]
        }, over)
    }
    readonly property var coreLines: [
        { key: "engine-state", heading: "The engine", text: "Keep the engine off and the ignition on." },
        { key: "lockout", heading: "A lockout", text: "Wrong keys lock the module out for a while." }
    ]

    Component {
        id: dialogMaker
        UnlockDialog { width: 600 }
    }
    Component {
        id: pageMaker
        DiagnosticsPage { width: 900; height: 1600 }
    }
    SignalSpy { id: unlockSpy; signalName: "unlockChosen" }
    SignalSpy { id: cancelSpy; signalName: "cancelChosen" }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
    }
    function cleanup() {
        unlockSpy.target = null
        cancelSpy.target = null
        unlockSpy.clear()
        cancelSpy.clear()
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
    }
    function find(page, name) {
        const item = findChild(page, name)
        verify(item, name + " exists")
        return item
    }
    function dialog(conversation) {
        const d = createTemporaryObject(dialogMaker, testCase.parent, { conversation: conversation, lines: coreLines })
        verify(d)
        unlockSpy.target = d
        cancelSpy.target = d
        return d
    }

    function test_theQuestionShowsCoresTwoLinesInFull() {
        const d = dialog(entry({}))
        compare(find(d, "unlockTitle").text, "Unlock ECU 0x7E8 (ecm)?")
        compare(find(d, "unlockLine_engine-state").children[1].text,
                "Keep the engine off and the ignition on.")
        compare(find(d, "unlockLine_lockout").children[1].text,
                "Wrong keys lock the module out for a while.")
        compare(find(d, "unlockConfirm").text, "Unlock this module")
    }

    function test_aLevelIsAChoiceOnlyWithMoreThanOne() {
        const one = dialog(entry({}))
        verify(!find(one, "unlockLevels").visible)
        mouseClick(find(one, "unlockConfirm"))
        compare(unlockSpy.count, 1)
        compare(unlockSpy.signalArguments[0][0], 1)

        unlockSpy.clear()
        const two = dialog(entry({ levels: [{ level: 1, delayMs: 0 }, { level: 3, delayMs: 0 },
                                            { level: 1, delayMs: 0 }] }))
        verify(find(two, "unlockLevels").visible)
        verify(find(two, "unlockLevel_1").checked, "the first is chosen until another is")
        compare(find(two, "unlockLevel_1").text, "Level 0x01")
        mouseClick(find(two, "unlockLevel_3"))
        verify(find(two, "unlockLevel_3").checked)
        mouseClick(find(two, "unlockConfirm"))
        compare(unlockSpy.count, 1)
        compare(unlockSpy.signalArguments[0][0], 3)
    }

    function test_whileAskingTheWordCannotBeSentAgain() {
        const d = dialog(entry({}))
        d.asking = true
        verify(!find(d, "unlockConfirm").enabled)
        compare(find(d, "unlockNote").text, "Asking the module...")
        d.asking = false
        d.note = "Unlock refused: the module is busy"
        verify(find(d, "unlockConfirm").enabled)
        compare(find(d, "unlockNote").text, "Unlock refused: the module is busy")
        mouseClick(find(d, "unlockCancel"))
        compare(cancelSpy.count, 1)
    }

    function test_unlockIsOfferedOnlyToATalkingModuleNotYetUnlocked() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        verify(page.canUnlock(entry({})))
        verify(page.canUnlock(entry({ unlock: "failed", nrc: 0x35 })))
        verify(!page.canUnlock(entry({ unlock: "unlocked" })))
        verify(!page.canUnlock(entry({ unlock: "seed" })), "an unlock under way")
        verify(!page.canUnlock(entry({ state: "declined" })))
        verify(!page.canUnlock(entry({ state: "ended" })))
        verify(!page.canUnlock(entry({ levels: [] })), "no level declared")
        verify(!page.canUnlock(null))
    }

    function test_theRowFollowsTheUnlock() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        compare(page.unlockText(entry({})), "")
        compare(page.unlockText(entry({ unlock: "seed" })), "Unlocking...")
        compare(page.unlockText(entry({ unlock: "unlocked", level: 1 })), "Unlocked, level 0x01")
        page.nowMs = 100000
        compare(page.unlockText(entry({ unlock: "failed", level: 1, nrc: 0x35, delayEndsMs: 107500 })),
                "The module refused the key for level 0x01: invalid key (0x35). Try again in 8 s")
        page.nowMs = 107000
        compare(page.unlockText(entry({ unlock: "failed", level: 1, nrc: 0x35, delayEndsMs: 107500 })),
                "The module refused the key for level 0x01: invalid key (0x35). Try again in 1 s",
                "the wait counts down with the clock")
        compare(page.unlockText(entry({ unlock: "failed", level: 1, nrc: 0x35, delayEndsMs: 90000 })),
                "The module refused the key for level 0x01: invalid key (0x35)")
        compare(page.unlockText(entry({ unlock: "failed", level: 1, nrc: 0, delayEndsMs: 90000 })),
                "The module didn't take the key for level 0x01")
        compare(page.unlockText(entry({ unlock: "lost" })), "Locked again; the module locks when a session ends")
        compare(page.unlockText(entry({ unlock: "delayed", delayEndsMs: 137000 })),
                "The module asks for a wait: 30 s")
    }

    function test_aTalkingModulesCardOpensTheQuestionAndShowsARefusal() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        compare(Harness.connectNow("mock://demo"), "")
        tryVerify(() => Bridge.diagnostics.length === 1, 2000)
        const card = find(page, "ecu_0x7E8")
        verify(!find(card, "unlockOpen").visible, "no plugin talks to the mock")
        verify(!find(page, "unlockDialog").visible)

        page.conversations = [entry({ rx: 0x7E8 })]
        tryVerify(() => find(page, "ecu_0x7E8").conversation !== null)
        const open = find(find(page, "ecu_0x7E8"), "unlockOpen")
        verify(open.visible)
        mouseClick(open)
        verify(find(page, "unlockDialog").visible)
        compare(page.unlocking, 0)
        verify(!find(find(page, "ecu_0x7E8"), "unlockOpen").visible, "the question is open")
        mouseClick(find(page, "unlockConfirm"))
        compare(find(page, "unlockNote").text, "The plugin isn't talking to this module")
        verify(!page.unlockAsking)
        mouseClick(find(page, "unlockCancel"))
        verify(!find(page, "unlockDialog").visible)
    }

    function test_aNewQuestionStartsAtTheFirstLevel() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        const two = [{ level: 1, delayMs: 0 }, { level: 3, delayMs: 0 }]
        page.conversations = [entry({ levels: two }), entry({ channel: 1, rx: 0x7E9, levels: two })]
        page.unlockOpen(page.conversations[0])
        find(page, "unlockLevel_3").clicked()
        verify(find(page, "unlockLevel_3").checked)
        find(page, "unlockCancel").clicked()
        page.unlockOpen(page.conversations[1])
        verify(find(page, "unlockLevel_1").checked, "the earlier pick is not carried over")
    }

    function test_aReconnectClearsTheLastUnlockAnswer() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        Bridge.consent.unlockAnswered(0, false, "Unlock refused: busy")
        compare(page.unlockText(entry({})), "Unlock refused: busy")
        compare(Harness.connectNow("mock://demo"), "")
        compare(page.unlockText(entry({})), "")
    }

    function test_theQuestionClosesWhenTheModuleStopsTalking() {
        const page = createTemporaryObject(pageMaker, testCase.parent)
        verify(page)
        page.conversations = [entry({})]
        page.unlockOpen(page.conversations[0])
        compare(page.unlocking, 0)
        page.conversations = [entry({ state: "ended" })]
        compare(page.unlocking, -1)
    }
}
