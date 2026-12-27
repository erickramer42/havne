
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Item {
    id: driveStatus
    required property DashboardPage host
    objectName: "driveStatusLine"
    visible: driveStatus.host.drivePart.driving
    x: 0
    y: driveStatus.host.driveInsetTop
    width: driveStatus.host.width
    height: 28
    readonly property real chipOverhang: driveStatus.visible ? Math.max(0, Theme.touchTarget - height) : 0
    ThemedButton {
        id: exitChip
        objectName: "driveExitChip"
        z: 1
        anchors { right: parent.right; rightMargin: driveStatus.host.margin; top: parent.top }
        height: Theme.touchTarget
        width: Math.max(Theme.touchTarget, implicitWidth)
        visible: driveStatus.host.drivePart.driving && driveStatus.host.drivePart.barsShown === 0
        text: qsTr("Exit")
        Accessible.name: qsTr("Exit drive: leave the full-screen gauges")
        onClicked: driveStatus.host.drivePart.leaveDrive(true)
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: driveStatus.host.margin
        anchors.rightMargin: driveStatus.host.margin + (exitChip.visible ? exitChip.width : 0)
        spacing: 6
        Rectangle {
            objectName: "driveStatusDot"
            implicitWidth: Theme.compact ? 12 : 8
            implicitHeight: implicitWidth
            radius: implicitWidth / 2
            color: Theme.linkColor(Bridge.linkState)
        }
        Label {
            textFormat: Text.PlainText
            objectName: "driveStatusWord"
            font.pixelSize: Theme.fontGlance
            color: Theme.text
            text: Theme.linkShortLabel(Bridge.linkState)
        }
        Label {
            textFormat: Text.PlainText
            objectName: "driveStatusAddress"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            elide: Text.ElideRight
            font.pixelSize: Theme.fontGlance
            color: Theme.textDim
            text: driveStatus.host.drivePart.driveHintUp ? qsTr("Tap for the controls")
                : qsTr("· %1").arg(SessionLabel.address(Bridge.uriLabel))
        }
        Label {
            textFormat: Text.PlainText
            objectName: "driveStatusRun"
            visible: Bridge.logActive || Bridge.recordingActive || driveStatus.host.drivePart.driveLogEnded
            font.pixelSize: Theme.fontGlance
            color: Theme.text
            text: Bridge.logActive ? qsTr("Log")
                : Bridge.armedRecording ? qsTr("Recording (window %1)").arg(Bridge.armedWindows)
                : Bridge.armedActive ? qsTr("Armed")
                : driveStatus.host.drivePart.driveLogEnded ? qsTr("Log ended") : qsTr("Recording")
        }
        Label {
            textFormat: Text.PlainText
            objectName: "driveStatusTime"
            visible: Bridge.logActive
            font.family: Theme.valueFamily
            font.features: { "tnum": 1 }
            font.pixelSize: Theme.fontGlance
            color: Theme.text
            text: driveStatus.host.driveLogTime
        }
        Label {
            textFormat: Text.PlainText
            objectName: "driveStatusDetail"
            readonly property string detail:
                Bridge.logActive ? driveStatus.host.driveLogSize
              : !Bridge.recordingActive || Bridge.markCount === 0 ? ""
              : Bridge.markCount === 1 ? qsTr("1 mark")
              : qsTr("%1 marks").arg(Bridge.markCount)
            visible: detail !== ""
            font.pixelSize: Theme.fontGlance
            color: Theme.textDim
            text: qsTr("· %1").arg(detail)
        }
    }
}
