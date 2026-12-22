import QtQuick
import QtQuick.Controls

AbstractButton {
    id: control
    property string iconName: ""
    property string label: ""
    property bool active: false
    property bool showLabel: true

    implicitHeight: Math.max(48, Theme.touchTarget)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: control.label
    Accessible.description: control.active ? qsTr("The page shown") : ""

    ToolTip {
        id: tip
        visible: !control.showLabel && (control.hovered || control.visualFocus)
        delay: 400
        text: control.label
        contentItem: Text {
            text: tip.text
            textFormat: Text.PlainText
            font: tip.font
            color: tip.palette.toolTipText
        }
    }

    background: Rectangle {
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radius
        color: control.active ? Theme.elevated
             : control.hovered ? Qt.alpha(Theme.primary, 0.08)
             : "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: Theme.text
    }
    contentItem: Item {
        NavIcon {
            id: glyph
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 24
            height: 24
            name: control.iconName
            color: control.active ? (Theme.nightActive ? Theme.text : Theme.primary) : Theme.textDim
        }
        Label {
            textFormat: Text.PlainText
            visible: control.showLabel
            anchors.left: glyph.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: control.label
            elide: Text.ElideRight
            color: control.active ? Theme.text : Theme.textDim
            font.weight: control.active ? Font.DemiBold : Font.Normal
        }
    }
}
