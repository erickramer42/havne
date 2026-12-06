
import QtQuick
import QtTest
import App

TestCase {
    id: testCase
    name: "DrivePlatform"
    when: windowShown

    Component { id: awakeComponent; KeepAwake {} }
    Component { id: windowComponent; QtObject { property int visibility: Window.Maximized } }
    SignalSpy { id: keepSpy; target: PhoneWindow; signalName: "keepScreenOnChanged" }
    SignalSpy { id: orientationSpy; target: PhoneWindow; signalName: "orientationChanged" }

    function cleanup() {
        Immersive.leave()
        PhoneWindow.setKeepScreenOn(false)
        PhoneWindow.lockOrientation("follow")
    }

    function test_keepAwakeIsTheTable_data() {
        return [{ tag: "connected, power, any page", c: true, p: true, d: false, want: true },
                { tag: "connected, power, on Dash", c: true, p: true, d: true, want: true },
                { tag: "connected, battery, on Dash", c: true, p: false, d: true, want: true },
                { tag: "connected, battery, another page", c: true, p: false, d: false, want: false },
                { tag: "no session, power", c: false, p: true, d: true, want: false },
                { tag: "no session, battery", c: false, p: false, d: true, want: false }]
    }
    function test_keepAwakeIsTheTable(data) {
        const a = createTemporaryObject(awakeComponent, testCase)
        compare(a.keepAwake(data.c, data.p, data.d), data.want)
    }

    function awake(props) {
        const a = createTemporaryObject(awakeComponent, testCase, Object.assign({ mobile: true,
            active: true, readPower: () => false }, props))
        verify(a)
        return a
    }

    function test_theScreenFlagFollowsTheRule() {
        let power = false
        const a = awake({ readPower: () => power })
        compare(PhoneWindow.keepScreenOn, false)
        a.connected = true
        a.dashShown = true
        tryCompare(PhoneWindow, "keepScreenOn", true)
        a.dashShown = false
        tryCompare(PhoneWindow, "keepScreenOn", false, 3000, "off Dash on battery it sleeps")
        power = true
        findChild(a, "powerTimer").triggered()
        tryCompare(PhoneWindow, "keepScreenOn", true)
        a.connected = false
        tryCompare(PhoneWindow, "keepScreenOn", false, 3000, "no session, no flag")
        const desktop = awake({ mobile: false })
        desktop.connected = true
        desktop.dashShown = true
        compare(desktop.wanted, false, "the desktop form never asks")
        compare(PhoneWindow.keepScreenOn, false)
    }

    function test_leavingTheForegroundClearsIt() {
        const a = awake()
        a.connected = true
        a.dashShown = true
        tryCompare(PhoneWindow, "keepScreenOn", true)
        a.active = false
        tryCompare(PhoneWindow, "keepScreenOn", false)
        a.active = true
        tryCompare(PhoneWindow, "keepScreenOn", true, 3000, "and it's asked again on return")
    }

    function test_powerIsReadOnTheTimerOnlyWhileItMatters() {
        let reads = 0
        const a = awake({ readPower: () => { reads++; return true } })
        const timer = findChild(a, "powerTimer")
        compare(timer.interval, 5000)
        verify(!timer.running, "no session, no reading")
        compare(reads, 0)
        a.connected = true
        tryVerify(() => reads === 1, 3000, "read as soon as a session connects")
        compare(a.hasPower, true)
        a.active = false
        verify(!timer.running, "not in the background")
        a.active = true
        verify(timer.running, "running again in front")
        a.mobile = false
        verify(!timer.running, "never on the desktop")
        let again = 0
        const b = awake({ connected: true, readPower: () => { again++; return false } })
        findChild(b, "powerTimer").interval = 10
        tryVerify(() => again >= 3, 3000, "the reading repeats")
    }

    function test_immersiveRestoresTheExactVisibility_data() {
        return [{ tag: "a phone's maximized window", from: Window.Maximized },
                { tag: "a windowed window", from: Window.Windowed },
                { tag: "already full screen", from: Window.FullScreen }]
    }
    function test_immersiveRestoresTheExactVisibility(data) {
        const w = createTemporaryObject(windowComponent, testCase, { visibility: data.from })
        Immersive.enter(w, "phone")
        compare(w.visibility, Window.FullScreen)
        Immersive.leave()
        compare(w.visibility, data.from)
    }

}
