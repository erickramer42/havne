
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

pragma ComponentBehavior: Bound

Rectangle {
    id: home
    color: Theme.bg

    property var recents: []
    property string vehicleUri: ""
    property var adapters: []
    property var profileWords: ({})
    property var profileNames: ({})
    property string tapped: ""
    property bool animated: true
    property var vehicles: ({})
    property var journals: JSON.parse(JSON.stringify(Bridge.operation.journals))
    property var storePlugins: []
    property bool canRecover: true
    onRecentsChanged: tapped = ""
    onVehicleUriChanged: tapped = ""

    signal connectToUri(string uri)
    signal otherAddressRequested()
    signal logRequested()
    signal listShown()
    signal dashboardRequested()
    signal recoverRequested(var journal)

    property var connectedAt: null
    Connections {
        target: Bridge
        function onConnectedChanged() { home.connectedAt = Bridge.connected ? new Date() : null }
    }
    Component.onCompleted: {
        if (Bridge.connected)
            connectedAt = new Date()
        Bridge.operation.refreshJournals()
    }
    onJournalsChanged: storePlugins = journals.length > 0 ? JSON.parse(JSON.stringify(Bridge.plugins())) : []

    function profileKey(uri) {
        const found = /[?&]profile=([^&]+)/.exec(uri)
        return found ? SessionLabel.decoded(found[1]) : ""
    }
    function profileOf(uri) {
        const found = /[?&]profile=([^&]+)/.exec(uri)
        if (!found)
            return qsTr("default")
        const name = SessionLabel.decoded(found[1])
        const plugin = SessionLabel.nameIn(profileNames, name)
        return plugin !== undefined ? plugin : name
    }

    Flickable {
        id: flick
        objectName: "homeFlick"
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.height + 2 * Theme.pageMargin)
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ColumnLayout {
            id: column
            objectName: "homeColumn"
            width: Math.min(560, flick.width - 2 * Theme.pageMargin)
            x: (flick.width - width) / 2
            y: Theme.pageMargin
            spacing: Theme.spacing * 2

            RowLayout {
                objectName: "homeHeader"
                Layout.fillWidth: true
                spacing: 16

                Rectangle {
                    id: logo
                    objectName: "homeLogo"
                    implicitWidth: 96; implicitHeight: 96   // layout-managed: implicit, not width/height
                    radius: Theme.radius
                    color: Theme.surface

                    readonly property real maxRpm: 8000
                    readonly property real redline: 6500
                    readonly property real cx: width / 2
                    readonly property real cy: height / 2
                    readonly property real r: 38
                    readonly property real tickOuter: r * 0.76
                    readonly property color litColor: rpm >= redline ? Theme.gaugeDanger
                                                    : rpm >= 4500 ? Theme.gaugeWarn
                                                    : Theme.success
                    readonly property real idle: 800
                    property real rpm: idle
                    property real target: idle
                    onTargetChanged: rpm = target

                    // qmllint disable missing-property
                    property bool appActive: Qt.application.state === Qt.ApplicationActive
                    // qmllint enable missing-property
                    readonly property bool live: home.animated && home.visible && appActive
                    property bool swept: false
                    readonly property bool sweeping: sweep.running
                    onLiveChanged: startOrStop()
                    Component.onCompleted: startOrStop()
                    function startOrStop() {
                        if (live && !swept) {
                            swept = true
                            sweep.start()
                        } else if (!live) {
                            sweep.complete()
                            release.stop()
                            target = idle
                            rpm = idle
                        }
                    }

                    function angleOf(v) { return 135 + v / maxRpm * 270 }

                    SequentialAnimation {
                        id: sweep
                        NumberAnimation {
                            target: logo; property: "rpm"; to: logo.redline
                            duration: 550; easing.type: Easing.InOutCubic
                        }
                        PauseAnimation { duration: 100 }
                        NumberAnimation {
                            target: logo; property: "rpm"; to: logo.idle
                            duration: 550; easing.type: Easing.InOutCubic
                        }
                    }

                    Behavior on rpm {
                        enabled: logo.live && !logo.sweeping
                        SpringAnimation {
                            spring: logo.target > logo.rpm ? 4.5 : 1.6
                            damping: 0.3
                            epsilon: 1
                        }
                    }

                    Timer {
                        id: blip
                        objectName: "logoBlip"
                        running: logo.live && logo.swept && !logo.sweeping
                        interval: 3500
                        repeat: true
                        onTriggered: {
                            const roll = Math.random()
                            logo.target = roll < 0.15 ? 6600 + Math.random() * 400
                                        : roll < 0.5 ? 3500 + Math.random() * 1500
                                        : 1800 + Math.random() * 1200
                            release.interval = 150 + Math.random() * 150
                            release.start()
                            interval = 2500 + Math.random() * 4000
                        }
                    }
                    Timer {
                        id: release
                        onTriggered: logo.target = logo.idle
                    }

                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: Qt.alpha(Theme.gaugeTick, 0.12)
                            strokeWidth: 1
                            fillGradient: RadialGradient {
                                centerX: logo.cx; centerY: logo.cy - logo.r * 0.35
                                centerRadius: logo.r * 1.25
                                focalX: logo.cx; focalY: logo.cy - logo.r * 0.35
                                GradientStop { position: 0.0; color: Theme.elevated }
                                GradientStop { position: 1.0; color: Theme.bg }
                            }
                            PathAngleArc {
                                centerX: logo.cx; centerY: logo.cy
                                radiusX: logo.r; radiusY: logo.r
                                startAngle: 0; sweepAngle: 360
                            }
                        }
                    }

                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        GaugeArc {
                            centerX: logo.cx; centerY: logo.cy; radius: logo.tickOuter - 3
                            startAngle: logo.angleOf(logo.redline)
                            sweepAngle: logo.angleOf(logo.maxRpm) - startAngle
                            strokeColor: Qt.alpha(Theme.gaugeDanger, logo.rpm >= logo.redline ? 0.6 : 0.22)
                            strokeWidth: 6
                        }
                        GaugeArc {
                            centerX: logo.cx; centerY: logo.cy; radius: logo.r * 0.88
                            startAngle: logo.angleOf(0); sweepAngle: 270
                            strokeColor: Qt.alpha(Theme.gaugeTick, 0.08)
                            strokeWidth: 3
                        }
                        GaugeArc {
                            centerX: logo.cx; centerY: logo.cy; radius: logo.r * 0.88
                            startAngle: logo.angleOf(0)
                            sweepAngle: logo.angleOf(logo.rpm) - startAngle
                            strokeColor: logo.litColor
                            strokeWidth: 3
                        }
                    }

                    Repeater {
                        model: 17
                        delegate: Item {
                            id: tick
                            required property int index
                            readonly property real v: index * 500
                            readonly property bool major: index % 2 === 0

                            width: logo.width; height: logo.height
                            rotation: logo.angleOf(v) + 90   // 0 degrees rotation = 12 o'clock

                            Rectangle {
                                antialiasing: true
                                width: tick.major ? 2 : 1
                                height: tick.major ? 6 : 3.5
                                x: logo.cx - width / 2
                                y: logo.cy - logo.tickOuter
                                color: tick.v >= logo.redline ? Theme.gaugeDanger
                                     : tick.major ? Theme.gaugeTick : Qt.alpha(Theme.gaugeTick, 0.5)
                            }
                        }
                    }

                    Text {
                        textFormat: Text.PlainText
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: logo.cy + logo.r * 0.42
                        text: qsTr("RPM")
                        font.pixelSize: 8
                        color: Theme.textDim
                    }

                    Shape {
                        width: logo.width; height: logo.height
                        rotation: logo.angleOf(logo.rpm)
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            id: needle
                            readonly property real len: logo.r * 0.80
                            readonly property real tail: logo.r * 0.18
                            strokeColor: "transparent"
                            fillColor: Theme.gaugeDanger
                            startX: logo.cx - needle.tail; startY: logo.cy - 1
                            PathLine { x: logo.cx; y: logo.cy - 1.6 }
                            PathLine { x: logo.cx + needle.len; y: logo.cy - 0.4 }
                            PathLine { x: logo.cx + needle.len; y: logo.cy + 0.4 }
                            PathLine { x: logo.cx; y: logo.cy + 1.6 }
                            PathLine { x: logo.cx - needle.tail; y: logo.cy + 1 }
                            PathLine { x: logo.cx - needle.tail; y: logo.cy - 1 }
                        }
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: 9; height: width; radius: width / 2
                        border.color: Qt.alpha(Theme.text, 0.10)
                        border.width: 1
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Theme.elevatedLight }
                            GradientStop { position: 1.0; color: Theme.bg }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Havne")
                        font.pixelSize: Theme.fontHero
                        font.bold: true
                        color: Theme.text
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "homeCoreVersion"
                        text: qsTr("core %1").arg(Bridge.coreVersion)
                        font.pixelSize: Theme.fontCaption
                        color: Theme.textDim
                    }
                }
            }

            HomeJournals {
                objectName: "homeJournals"
                visible: home.journals.length > 0
                Layout.fillWidth: true
                journals: home.journals
                vehicles: home.vehicles
                plugins: home.storePlugins
                connected: Bridge.connected
                canRecover: home.canRecover
                onRecoverRequested: j => home.recoverRequested(j)
            }

            ConnectList {
                objectName: "homeConnectList"
                replayHint: false
                visible: !Bridge.connected
                Layout.fillWidth: true
                recents: home.recents
                vehicleUri: home.vehicleUri
                adapters: home.adapters
                profileWords: home.profileWords
                tapped: home.tapped
                onPicked: uri => home.tapped = uri
                onConnectTo: uri => home.connectToUri(uri)
                onOtherAddress: home.otherAddressRequested()
                onShowLog: home.logRequested()
                onShown: home.listShown()
            }

            Rectangle {
                objectName: "homeSession"
                visible: Bridge.connected
                Layout.fillWidth: true
                implicitHeight: sessionColumn.implicitHeight + 24
                color: Theme.surface
                radius: Theme.radiusCard
                border.width: 1
                border.color: Theme.hairline

                ColumnLayout {
                    id: sessionColumn
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                    spacing: 6

                    RowLayout {
                        spacing: 8
                        Rectangle {
                            objectName: "linkDot"
                            implicitWidth: 10; implicitHeight: 10   // layout-managed
                            radius: 5
                            color: Theme.linkColor(Bridge.linkState)
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "linkLabel"
                            text: Theme.linkLabel(Bridge.linkState)
                            font.pixelSize: Theme.fontEmphasis
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "homeSessionAddress"
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        color: Theme.text
                        text: SessionLabel.address(Bridge.uriLabel)
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "homeSessionDetail"
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: Theme.fontCaption
                        color: Theme.textDim
                        readonly property string reads: SessionLabel.reads(
                            home.profileKey(Bridge.currentUri), home.profileNames, Bridge.vehicleLabel)
                        text: (reads !== "" ? [reads]
                               : [qsTr("Profile %1").arg(home.profileOf(Bridge.currentUri))]
                                 .concat(Bridge.vehicleLabel !== "" ? [Bridge.vehicleLabel] : []))
                              .concat(home.connectedAt !== null
                                      ? [qsTr("since %1").arg(Qt.formatTime(home.connectedAt,
                                                                             Locale.ShortFormat))]
                                      : [])
                              .join(" · ")
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Layout.topMargin: 6
                        spacing: 8
                        ThemedButton {
                            objectName: "homeDashboard"
                            text: qsTr("Dashboard")
                            onClicked: home.dashboardRequested()
                        }
                        ThemedButton {
                            objectName: "homeDisconnect"
                            flat: true
                            enabled: !Bridge.disconnecting
                            text: Bridge.disconnecting ? qsTr("Disconnecting…") : qsTr("Disconnect")
                            onClicked: WriteGuard.disconnect()
                        }
                    }
                }
            }

            Label {
                textFormat: Text.PlainText
                objectName: "homeHint"
                visible: !Bridge.connected
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.textDim
                text: qsTr("Connect from here. An adapter reads the vehicle's picked plugin; choose "
                           + "anything else under Settings > Connection. To play a recording back, "
                           + "open Recordings.")
            }
        }
    }
}
