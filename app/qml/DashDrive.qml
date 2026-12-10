
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: part
    required property DashboardPage host
    visible: false

    property bool driving: false
    property bool barsUp: false          // the reveal
    property bool barsHeld: false        // a fault or a log's notice keeps them up
    property int driveHideMs: 4000
    property string driveOrientation: "follow"
    property real driveTabBarHeight: 0
    property real driveInsetTop: 0
    property real driveInsetBottom: 0
    property string driveLogTime: ""
    property string driveLogSize: ""   // "" until the header shows one
    property var driveWindow: Window.window

    property real barsShown: driving && barsUp ? 1 : 0
    Behavior on barsShown { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

    property bool driveHintUp: false
    function isReplay(uri) { return uri.toLowerCase().startsWith("replay://") }

    function enterDrive() {
        if (driving || !part.host.phoneForm || !Bridge.connected || part.host.editing || part.host.phoneEdit)
            return
        part.host.closePanel()
        part.host.cancelHold()
        barsUp = false
        barsHeld = false
        driving = true
        part.host.layoutStore.phoneDrive = true
        Immersive.enter(driveWindow, part.host.form)
        PhoneWindow.lockOrientation(driveOrientation)
        if (part.host.layoutStore.driveHints < 3) {
            ++part.host.layoutStore.driveHints
            driveHintUp = true
        }
    }
    function leaveDrive(forGood) {
        if (!driving)
            return
        driving = false
        barsUp = false
        barsHeld = false
        driveHintUp = false
        driveLogEnded = false
        if (forGood)
            part.host.layoutStore.phoneDrive = false
        Immersive.leave()
        PhoneWindow.lockOrientation("follow")
    }
    Component.onDestruction: leaveDrive(false)

    function driveTap() {
        barsUp = !barsUp
        barsHeld = false
        driveHintUp = false
    }
    function driveBack() {
        if (!driving)
            return false
        if (barsUp)
            leaveDrive(true)
        else
            barsUp = true
        return true
    }
    function goBack() {
        if (driveBack())
            return true
        if (part.host.panel !== "") {
            part.host.closePanel()
            return true
        }
        if (part.host.editing) {
            part.host.stopEditing()
            return true
        }
        return false
    }
    function raiseBars(attention) {
        if (!driving)
            return
        if (attention) {
            barsUp = true
            barsHeld = true
        } else if (!driveFault && !driveNotice) {
            barsHeld = false
        }
    }
    function raisesBars(state) { return state === "fault" }
    readonly property bool driveFault: driving && raisesBars(Bridge.linkState)
    readonly property bool driveNotice: driving && Bridge.logNotice !== ""
    onDriveFaultChanged: raiseBars(driveFault)
    onDriveNoticeChanged: raiseBars(driveNotice)

    Timer {
        id: driveHideTimer
        objectName: "driveHideTimer"
        interval: part.driveHideMs
        running: part.driving && part.barsUp && !part.barsHeld && part.driveHideMs > 0
        onTriggered: part.barsUp = false
    }
    function barTouched() {
        ++barTouches
        if (driveHideTimer.running)
            driveHideTimer.restart()
    }
    property int barTouches: 0    // counted for the tests
    Timer {
        objectName: "driveHintTimer"
        interval: part.driveHideMs > 0 ? part.driveHideMs : 4000
        running: part.driveHintUp
        onTriggered: part.driveHintUp = false
    }
    property bool driveLogEnded: false
    Connections {
        target: Bridge
        function onLogStopped(folder, byUser) {
            if (part.driving && byUser)
                part.driveLogEnded = true
        }
    }
    Timer {
        objectName: "driveLogEndedTimer"
        interval: part.driveHideMs > 0 ? part.driveHideMs : 4000
        running: part.driveLogEnded
        onTriggered: part.driveLogEnded = false
    }
}
