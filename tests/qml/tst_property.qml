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

    function test_connectAndDisconnectEnd() {
        const steps = [["connectButton", "mock://demo"], ["disconnectButton"],
                       ["keepAwakeBox"], ["connectButton", "mock://demo"], ["homeDisconnect"],
                       ["keepAwakeBox"]]
        if (Harness.fakeDllPath !== "")
            steps.push(["connectButton", fakeUri("?profile=raw")], ["disconnectButton"])
        compare(walk(steps), "")
    }
}
