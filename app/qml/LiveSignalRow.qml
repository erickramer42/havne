import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: signalDelegate
    required property LiveViewPage host
    required property int index
    required property int row
    required property string name
    required property string signalLabel
    required property string unit
    required property double value
    required property int decimals
    required property string text          // a text row's value
    required property string label         // an enum value's word
    required property string refused       // its ECU's refusal in words, or ""
    required property string refusedCode   // that reply's bytes ("7F 22 31"), or ""
    required property bool isText
    required property bool subscribed
    required property bool hasValue
    required property bool unasked          // the focus leaves it unasked
    required property string unaskedWhy
    required property string tag
    required property string description
    required property double ageMs
    required property var model
    readonly property int alertLevel: Bridge.connected && hasValue
                                      ? (host.alertLevels[String(model.id)] ?? 0) : 0

    // trap: the description card is no ToolTip or Popup, which draw unscaled beside a zoomed row
    property bool aboutShown: false
    z: aboutShown ? 1 : 0

    height: host.rowHeight
    color: signalDelegate.index % 2 === 0 ? Theme.surface : Theme.bg
    Accessible.role: Accessible.ListItem
    Accessible.name: signalDelegate.signalLabel + (signalDelegate.tag !== "" ? ", " + signalDelegate.tag : "")
                     + ": " + valueLabel.text
                     + (alertLevel === 2 ? qsTr(", danger alert")
                        : alertLevel === 1 ? qsTr(", warning alert") : "")
    Accessible.description: signalDelegate.description

    RowLayout {
        id: rowLayout
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12

        ThemedCheckBox {
            id: plotBox
            objectName: "plotCheck"
            checked: signalDelegate.subscribed
            onToggled: Bridge.signalModel.toggleSubscribed(signalDelegate.row)
            Keys.onMenuPressed: signalDelegate.host.panesPart.openPaneMenu(signalDelegate.row, plotBox)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) {
                    signalDelegate.host.panesPart.openPaneMenu(signalDelegate.row, plotBox)
                    event.accepted = true
                }
            }
            Accessible.name: signalDelegate.isText
                             ? qsTr("Ask %1").arg(signalDelegate.signalLabel)
                             : qsTr("Plot %1").arg(signalDelegate.signalLabel)
        }
        Rectangle {
            id: swatch
            objectName: "swatch"
            readonly property color trace: signalDelegate.index >= 0
                                           ? signalDelegate.host.seriesColor(signalDelegate.row)
                                           : "transparent"
            implicitWidth: Theme.compact ? 16 : 10
            implicitHeight: implicitWidth
            radius: 2
            readonly property bool drawn: signalDelegate.subscribed && !signalDelegate.isText
            color: swatch.drawn ? swatch.trace : "transparent"
            border.width: 1
            border.color: swatch.trace
            opacity: swatch.drawn ? 1.0 : 0.5
            PaneDragArea {
                objectName: "swatchDrag"
                enabled: swatch.drawn
                anchors.centerIn: parent
                width: Math.max(parent.width, Theme.compact ? 24 : 16)
                height: signalDelegate.height
                panes: signalDelegate.host.panesPart
                row: signalDelegate.row
                onTapped: signalDelegate.host.panesPart.openPaneMenu(signalDelegate.row, swatch)
            }
        }
        Label {
            textFormat: Text.PlainText
            id: nameLabel
            objectName: "nameLabel"
            Accessible.ignored: true
            text: signalDelegate.signalLabel
            color: Theme.text
            Layout.fillWidth: true
            Layout.minimumWidth: Math.min(implicitWidth,
                                          Math.round(signalDelegate.width / 3))
            elide: Text.ElideRight
            HoverHandler {
                id: nameHover
                onHoveredChanged: {
                    if (hovered && signalDelegate.description !== "") {
                        aboutDelay.restart()
                    } else {
                        aboutDelay.stop()
                        signalDelegate.aboutShown = false
                    }
                }
            }
            Timer {
                id: aboutDelay
                interval: 400
                onTriggered: signalDelegate.aboutShown = nameHover.hovered
                                 && signalDelegate.description !== ""
            }
        }
        Label {
            textFormat: Text.PlainText
            id: tagLabel
            objectName: "tagLabel"
            Accessible.ignored: true
            visible: signalDelegate.tag !== ""
            text: signalDelegate.tag
            color: Theme.textDim
            font.pixelSize: Theme.fontGlance
            Layout.maximumWidth: Math.round(signalDelegate.width / 5)
            elide: Text.ElideRight
        }
        TextMetrics {
            id: refusedWords
            font: valueLabel.font
            text: signalDelegate.refused
        }
        Label {
            textFormat: Text.PlainText
            id: valueLabel
            objectName: "valueLabel"
            Accessible.ignored: true
            readonly property bool refusedFits:
                refusedWords.advanceWidth
                <= Math.min(Math.round(signalDelegate.width * 0.6),
                            signalDelegate.width - 24 - nameLabel.x
                            - nameLabel.implicitWidth - 12)
            text: !Bridge.connected ? qsTr("—")
                  : signalDelegate.refused !== ""
                    ? (refusedFits || signalDelegate.refusedCode === ""
                       ? signalDelegate.refused
                       : qsTr("Refused (%1)").arg(signalDelegate.refusedCode))
                  : signalDelegate.unasked ? qsTr("Not asked")
                  : signalDelegate.unaskedWhy === "room" ? qsTr("No room")
                  : !signalDelegate.hasValue
                    ? (Bridge.replayFinished ? qsTr("Not in this recording") : qsTr("—"))
                  : signalDelegate.isText ? signalDelegate.text
                  : signalDelegate.label !== "" ? signalDelegate.label
                  : NumberText.valueText(signalDelegate.value, signalDelegate.decimals,
                                   signalDelegate.unit)
            Layout.maximumWidth: Math.max(0, Math.min(
                Math.round(signalDelegate.width * 0.6),
                Math.floor(signalDelegate.width - 24 - Math.ceil(plotBox.width)
                           - Math.ceil(swatch.width)
                           - Math.ceil(nameLabel.Layout.minimumWidth)
                           - (tagLabel.visible ? Math.ceil(tagLabel.width) + rowLayout.spacing : 0)
                           - 3 * rowLayout.spacing)))
            elide: Text.ElideRight
            color: signalDelegate.alertLevel === 2 ? Theme.textOnAlertDanger
                   : signalDelegate.alertLevel === 1 ? Theme.textOnAlertWarn
                   : signalDelegate.refused !== ""
                     || ((signalDelegate.unasked || signalDelegate.unaskedWhy === "room") && Bridge.connected)
                   ? Theme.textDim : Theme.text
            leftPadding: signalDelegate.alertLevel === 2 ? 26
                         : signalDelegate.alertLevel === 1 ? 6 : 0
            rightPadding: signalDelegate.alertLevel > 0 ? 6 : 0
            background: Rectangle {
                objectName: "valueAlert"
                visible: signalDelegate.alertLevel > 0
                color: signalDelegate.alertLevel === 2 ? Theme.alertDangerFill
                                                       : Theme.alertWarnFill
                radius: Theme.radius
                DangerMark {
                    objectName: "valueAlertMark"
                    visible: signalDelegate.alertLevel === 2
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                    color: Theme.textOnAlertDanger
                    cutout: Theme.alertDangerFill
                }
            }
            font.pixelSize: Theme.fontEmphasis
            font.family: Theme.valueFamily
            font.features: Theme.valueFeatures
            opacity: signalDelegate.hasValue
                     && signalDelegate.ageMs > signalDelegate.host.staleMs
                         ? 0.45 : 1.0
            TapHandler {
                objectName: "unitFlipTap"
                acceptedButtons: Qt.RightButton
                onTapped: Bridge.signalModel.toggleUnitFlip(signalDelegate.row)
            }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onLongPressed: Bridge.signalModel.toggleUnitFlip(signalDelegate.row)
            }
        }
    }

    Rectangle {
        id: aboutTip
        objectName: "aboutTip"
        readonly property string text: signalDelegate.description
        readonly property var list: signalDelegate.ListView.view
        readonly property bool above: list !== null
            && signalDelegate.y - list.contentY + signalDelegate.height + height > list.height
            && signalDelegate.y - list.contentY >= height
        visible: signalDelegate.aboutShown
        x: Math.min(nameLabel.x + rowLayout.x, Math.max(0, signalDelegate.width - width))
        y: above ? -height : signalDelegate.height
        width: Math.min(320, signalDelegate.width - 24)
        height: aboutText.implicitHeight + 16
        radius: Theme.radius
        color: Theme.elevated
        border.width: 1
        border.color: Theme.outline
        Accessible.ignored: true
        Text {
            id: aboutText
            x: 8
            y: 8
            width: parent.width - 16
            text: aboutTip.text
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontBody
            color: Theme.text
            wrapMode: Text.Wrap
        }
    }
}
