
import QtQuick

Item {
    id: root
    visible: false

    property bool connected: false
    property bool dashShown: false
    property bool mobile: Theme.mobile
    // qmllint disable missing-property
    property bool active: Qt.application.state === Qt.ApplicationActive
    // qmllint enable missing-property
    property bool hasPower: false
    property var readPower: () => PhoneWindow.externalPower()

    function keepAwake(isConnected, isPowered, isOnDash) {
        return isConnected && (isPowered || isOnDash)
    }

    readonly property bool wanted: mobile && active && keepAwake(connected, hasPower, dashShown)
    onWantedChanged: PhoneWindow.setKeepScreenOn(wanted)

    Timer {
        objectName: "powerTimer"
        interval: 5000
        repeat: true
        triggeredOnStart: true
        running: root.mobile && root.connected && root.active
        onTriggered: root.hasPower = root.readPower()
    }
}
