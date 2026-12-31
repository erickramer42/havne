
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ToolBar {
    id: headerBar
    objectName: "headerBar"
    required property Main host
    property alias row: headerRow
    readonly property bool stacked: headerBar.host.dashSide
    readonly property bool connectsInPlace: headerBar.host.currentPage === headerBar.host.dashboardPage
                                            && headerBar.host.dashboardItem.headerConnects
    width: parent.width
    height: (stacked ? Math.ceil(headerRow.implicitHeight) : Theme.toolBarHeight) + headerBar.host.insetTop
    visible: !headerBar.host.driving
    topPadding: 0
    background: Rectangle {
        color: Theme.surface
        Rectangle {
            objectName: "headerRule"
            visible: !headerBar.stacked
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 1; color: Theme.hairline
        }
    }
    GridLayout {
        id: headerRow
        objectName: "headerRow"
        readonly property real touchMin: headerBar.host.isCompact ? Theme.touchTarget : 0
        readonly property bool overflowed: Bridge.connected && headerRow.width < 480 && !headerBar.stacked
        anchors.fill: parent
        anchors.topMargin: headerBar.host.insetTop
        anchors.leftMargin: headerBar.stacked ? 0 : 16
        anchors.rightMargin: headerBar.stacked ? 0 : 16
        columns: headerBar.stacked ? 2 : 99
        columnSpacing: headerBar.stacked ? 0 : 12
        rowSpacing: 4

        AbstractButton {
            id: menuButton
            objectName: "menuButton"
            visible: headerBar.host.navForm === "drawer"
            Layout.preferredWidth: Math.max(48, headerRow.touchMin)
            Layout.preferredHeight: headerBar.stacked ? Theme.touchTarget : -1
            Layout.fillHeight: !headerBar.stacked
            Layout.leftMargin: headerBar.stacked ? 0 : -12
            Accessible.name: qsTr("Open the menu")
            onClicked: headerBar.host.menuOpen = true
            background: Rectangle {
                radius: Theme.radius
                color: menuButton.down ? Theme.elevated : "transparent"
                border.width: menuButton.visualFocus ? 2 : 0
                border.color: Theme.text
            }
            contentItem: Item {
                NavIcon {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    name: "menu"
                    color: Theme.text
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            id: headerTitle
            objectName: "headerTitle"
            visible: !headerBar.stacked && (!(markButton.visible || startLogButton.visible
                                              || armedHost.visible || Bridge.logActive)
                                            || headerRow.width >= 420)
            text: qsTr("Havne")
            font.pixelSize: Theme.fontEmphasis
            font.weight: Font.DemiBold
            color: Theme.text
        }

        AbstractButton {
            id: pill
            objectName: "linkPill"
            readonly property color tone: (Bridge.connecting || Bridge.disconnecting)
                                        ? Theme.textDim
                                        : Theme.linkColor(Bridge.linkState)
            readonly property string stateWord:
                Bridge.connecting ? qsTr("Connecting…")
              : Bridge.disconnecting ? qsTr("Disconnecting…")
              : headerBar.host.isCompact || !headerTitle.visible
                ? headerBar.host.shortStatusWord(Bridge.linkState)
                : Theme.linkLabel(Bridge.linkState)
            readonly property string address: Bridge.connected ? SessionLabel.address(Bridge.uriLabel) : ""
            Layout.fillWidth: true
            Layout.fillHeight: !headerBar.stacked
            Layout.preferredHeight: headerBar.stacked ? Theme.touchTarget : -1
            Layout.preferredWidth: headerBar.stacked ? 0 : implicitWidth
            Layout.maximumWidth: headerBar.stacked ? Number.POSITIVE_INFINITY : implicitWidth
            Layout.minimumWidth: 32
            Layout.columnSpan: headerBar.stacked && !menuButton.visible ? 2 : 1
            implicitWidth: implicitContentWidth + leftPadding + rightPadding
            implicitHeight: implicitContentHeight
            leftPadding: headerBar.host.isCompact ? 0 : 12
            rightPadding: headerBar.host.isCompact ? 0 : 12
            topPadding: 0
            bottomPadding: 0
            enabled: headerBar.host.isCompact
            text: address !== "" ? qsTr("%1 · %2").arg(stateWord).arg(address) : stateWord
            readonly property string spoken: recordingNote.visible
                                             ? text + " " + recordingNote.text : text
            Accessible.name: enabled ? qsTr("%1: show the activity").arg(spoken) : spoken
            onClicked: headerBar.host.gotoPage(headerBar.host.logPage)
            background: Rectangle {
                color: pill.down ? Theme.elevated : "transparent"
                radius: Theme.radius
                border.width: pill.visualFocus ? 2 : 0
                border.color: Theme.text
            }
            contentItem: RowLayout {
                spacing: 8

                Rectangle {
                    implicitWidth: 8; implicitHeight: 8   // layout-managed
                    radius: 4
                    color: pill.tone
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "linkPillText"
                    Layout.fillWidth: true
                    Layout.minimumWidth: pill.address !== "" || headerRow.width >= 240
                                         ? implicitWidth : 0
                    Layout.maximumWidth: implicitWidth
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontCaption
                    color: Theme.text
                    text: pill.stateWord
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "linkPillAddress"
                    visible: pill.address !== ""
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: qsTr("· %1").arg(pill.address)
                }
                Label {
                    textFormat: Text.PlainText
                    id: recordingNote
                    objectName: "linkPillRecording"
                    visible: Bridge.connected && Bridge.recordingActive && !Bridge.logActive
                             && !Bridge.armedActive
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: qsTr("· recording")
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "linkPillChevron"
                    visible: pill.enabled && (pill.address === "" || headerRow.width >= 420)
                    Accessible.ignored: true
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: "›"   // a right angle quotation mark
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            id: frameRate
            objectName: "frameRate"
            visible: Theme.developerMode && headerRow.width >= 340 && !headerBar.stacked
            font.pixelSize: Theme.fontCaption
            font.features: Theme.valueFeatures
            color: Theme.textDim
            text: qsTr("%1 frames/s").arg(headerBar.host.framesPerSecond)
        }

        Item { Layout.fillWidth: true; visible: !headerBar.stacked }

        HeaderButton {
            id: markButton
            objectName: "markButton"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            visible: Bridge.recordingActive && (!Bridge.logActive || headerBar.host.headerHasRoom)
                     && (!Bridge.armedActive || Bridge.armedRecording)
            text: Bridge.markCount > 0 ? qsTr("Mark (%1)").arg(Bridge.markCount)
                                       : qsTr("Mark")
            Accessible.name: qsTr("Mark the recording")
            onClicked: Bridge.mark()
        }

        HeaderButton {
            id: startLogButton
            objectName: "startLogButton"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            highlighted: true
            visible: Bridge.connected && !Bridge.recordingActive
                     && !Bridge.currentUri.toLowerCase().startsWith("replay://")
            enabled: !Bridge.disconnecting && Bridge.signalModel.tickedCount > 0
            text: qsTr("Start log")
            Accessible.name: qsTr("Start a log of the ticked signals")
            onClicked: Bridge.startLog()
        }
        Item {
            id: armedHost
            objectName: "armedHost"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            visible: Bridge.connected && !Bridge.logActive
                     && (Bridge.armedActive || !Bridge.recordingActive)
                     && !Bridge.currentUri.toLowerCase().startsWith("replay://")
            implicitWidth: armedButton.implicitWidth
            implicitHeight: armedButton.implicitHeight
            Layout.minimumWidth: Theme.compact ? Theme.touchTarget : 0
            readonly property bool explaining: !armedButton.enabled && Bridge.armedWhy !== ""
            ToolTip {
                id: armedTip
                visible: armedHover.hovered && armedHost.explaining
                text: Bridge.armedWhy
                contentItem: Text {
                    text: armedTip.text
                    textFormat: Text.PlainText
                    font: armedTip.font
                    color: armedTip.palette.toolTipText
                    wrapMode: Text.Wrap
                }
            }
            HoverHandler { id: armedHover }
            TapHandler {
                objectName: "armedExplain"
                enabled: armedHost.explaining
                onTapped: Bridge.startArmed()
            }
        HeaderButton {
            id: armedButton
            objectName: "armedButton"
            anchors.fill: parent
            enabled: !Bridge.disconnecting
                     && (Bridge.armedActive || Bridge.armedWhy === "")
            checkable: true
            checked: Bridge.armedActive
            text: Bridge.armedRecording
                  ? (headerRow.width < 420 ? qsTr("Window %1")
                                           : qsTr("Recording (window %1)")).arg(Bridge.armedWindows)
                  : Bridge.armedActive ? qsTr("Armed") : qsTr("Arm")
            Accessible.name: Bridge.armedRecording
                             ? qsTr("Stop the armed recorder, recording window %1").arg(Bridge.armedWindows)
                             : Bridge.armedActive ? qsTr("Stop the armed recorder")
                                                  : qsTr("Arm a recorder for the conditions that record")
            Accessible.description: Bridge.armedActive ? "" : Bridge.armedWhy
            onToggled: toggle()
            onClicked: Bridge.armedActive ? Bridge.stopArmed() : Bridge.startArmed()
        }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "logReadout"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            visible: Bridge.logActive
            text: headerBar.host.headerHasRoom
                  ? qsTr("Logging %1").arg(headerBar.host.logReadoutText(
                        Bridge.logElapsedMs, Bridge.logBytes, true))
                  : headerBar.host.logReadoutText(Bridge.logElapsedMs, Bridge.logBytes,
                                        headerBar.host.logReadoutOneLine)
            horizontalAlignment: Text.AlignRight
            font.pixelSize: Theme.fontBody
            color: Theme.text
        }
        HeaderButton {
            objectName: "stopLogButton"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            highlighted: true
            visible: Bridge.logActive
            enabled: !Bridge.disconnecting
            text: qsTr("Stop log")
            onClicked: Bridge.stopLog()
        }

        HeaderButton {
            objectName: "disconnectButton"
            Layout.columnSpan: headerBar.stacked ? 2 : 1
            Layout.fillWidth: headerBar.stacked
            flat: Bridge.connected || Bridge.disconnecting
            highlighted: !flat && !(headerBar.host.currentPage === headerBar.host.dashboardPage
                                    && headerBar.host.dashboardItem.connectShown)
                         && !(headerBar.host.currentPage === headerBar.host.homePage
                              && !Bridge.connected)
            visible: !Bridge.logActive && !headerRow.overflowed
                     && (Bridge.connected || headerBar.host.currentPage !== headerBar.host.settingsPage)
            enabled: !Bridge.connecting && !Bridge.disconnecting
            text: Bridge.connected ? qsTr("Disconnect")
                : Bridge.disconnecting ? qsTr("Disconnecting…")
                : headerBar.connectsInPlace ? qsTr("Connect")
                : qsTr("Connect…")
            onClicked: {
                if (Bridge.connected)
                    WriteGuard.disconnect()
                else if (!(headerBar.connectsInPlace && headerBar.host.dashboardItem.connectFromHeader()))
                    headerBar.host.openConnect()
            }
        }

        HeaderButton {
            id: headerMore
            objectName: "headerMore"
            flat: true
            visible: !Bridge.logActive && headerRow.overflowed
            Layout.preferredWidth: Theme.touchTarget
            text: "\u22EE"
            Accessible.name: qsTr("More: Disconnect and the activity")
            onClicked: moreMenu.popup(headerMore, 0, headerMore.height)
            Menu {
                id: moreMenu
                objectName: "headerMoreMenu"
                PlainMenuItem {
                    objectName: "moreDisconnect"
                    implicitHeight: Theme.touchTarget
                    enabled: !Bridge.connecting && !Bridge.disconnecting
                    text: qsTr("Disconnect")
                    onTriggered: WriteGuard.disconnect()
                }
                PlainMenuItem {
                    objectName: "moreActivity"
                    implicitHeight: Theme.touchTarget
                    text: qsTr("Activity")
                    onTriggered: headerBar.host.gotoPage(headerBar.host.logPage)
                }
            }
        }
    }
}
