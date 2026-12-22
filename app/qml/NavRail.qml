import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: rail
    objectName: "navRail"
    required property Main host
    required property var pages
    readonly property bool wide: rail.host.menuWide

    implicitWidth: rail.wide ? 184 : 56
    color: Theme.surface

    Rectangle {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: 1
        color: Theme.hairline
    }

    component RailButton: AbstractButton {
        id: item
        property string iconName: ""
        property string label: ""
        property bool active: false
        Layout.fillWidth: true
        implicitHeight: 48
        hoverEnabled: true
        Accessible.name: item.label
        ToolTip.visible: !rail.wide && item.hovered
        ToolTip.delay: 400
        ToolTip.text: item.label
        background: Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: Theme.radius
            color: item.active ? Theme.elevated
                 : item.hovered ? Qt.alpha(Theme.primary, 0.08)
                 : "transparent"
            border.width: item.visualFocus ? 2 : 0
            border.color: Theme.text
        }
        contentItem: Item {
            NavIcon {
                id: glyph
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                name: item.iconName
                color: item.active ? Theme.primary : Theme.textDim
            }
            Label {
                textFormat: Text.PlainText
                visible: rail.wide
                anchors.left: glyph.right
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: item.label
                elide: Text.ElideRight
                color: item.active ? Theme.text : Theme.textDim
                font.weight: item.active ? Font.DemiBold : Font.Normal
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: 6
        anchors.rightMargin: 1
        spacing: 0

        Repeater {
            model: rail.pages
            delegate: RailButton {
                required property var modelData
                objectName: "rail_" + modelData.icon
                iconName: modelData.icon
                label: modelData.label
                active: rail.host.currentPage === modelData.page
                onClicked: rail.host.gotoPage(modelData.page)
            }
        }
        Item { Layout.fillHeight: true }
        RailButton {
            objectName: "railToggle"
            iconName: rail.wide ? "collapse" : "expand"
            label: rail.wide ? qsTr("Collapse menu") : qsTr("Expand menu")
            onClicked: rail.host.menuWide = !rail.host.menuWide
        }
    }
}
