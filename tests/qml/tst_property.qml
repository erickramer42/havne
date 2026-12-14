import QtQuick
import QtTest
import App
import AppTest

PropertyKit {
    name: "Property"

    function test_everyPageIsReachableAndBack() {
        const steps = [["connectButton", "mock://demo"]]
        for (let page = 0; page < pageNames.length; ++page)
            steps.push(["navBtn", page], ["Back key"])
        steps.push(["navBtn", 6], ["navBtn", 4], ["Back key"], ["navBtn", 4], ["Back key"])
        compare(walk(steps), "")
        compare(main.currentPage, main.settingsPage)
    }

    function test_noStaleLinkBannerAfterADisconnect() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        compare(walk([["fake: reads fail", "7"],
                      ["connectButton", fakeUri("?profile=raw&filter=0x7E8")],
                      ["fake: the link turns"], ["navBtn", 2],
                      ["disconnectButton"], ["connectButton", "mock://demo"],
                      ["homeDisconnect"]]), "")
    }

    function test_seededWalksHoldEveryInvariant() {
        const one = Harness.propertySeed() !== ""
        const first = one ? Number(Harness.propertySeed()) : 1
        compare(sweep(first, one ? 1 : Harness.propertyRounds(3), 40), "")
    }

    function test_aPlantedBreakShrinksToItsShortestSequence() {
        extraInvariants = [{ name: "planted", check: () => action === "Keep awake" && Bridge.connected ? "planted" : "" }]
        const steps = [["connectButton", "mock://demo"], ["navBtn", 2], ["Back key"],
                       ["developerBox"], ["keepAwakeBox"]]
        const r = replay(steps)
        compare(invariantOf(r.broke), "planted")
        const small = shrink(r.ran, "planted", 60000)
        verify(small.length <= 2, JSON.stringify(small))
        compare(small[small.length - 1][0], "keepAwakeBox")
    }

    function test_aWalkIsTheSameForTheSameSeed() {
        const a = explore(7, 6).ran
        compare(JSON.stringify(explore(7, 6).ran), JSON.stringify(a))
    }

    function test_connectAndDisconnectEnd() {
        const steps = [["connectButton", "mock://demo"], ["disconnectButton"],
                       ["keepAwakeBox"], ["connectButton", "mock://demo"], ["homeDisconnect"],
                       ["keepAwakeBox"]]
        if (Harness.fakeDllPath !== "")
            steps.push(["connectButton", fakeUri("?profile=raw")], ["disconnectButton"])
        compare(walk(steps), "")
    }
}
