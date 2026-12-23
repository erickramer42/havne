import QtQuick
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

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: 6
        anchors.rightMargin: 1
        spacing: 0

        Repeater {
            model: rail.pages
            delegate: NavButton {
                required property var modelData
                objectName: "rail_" + modelData.icon
                Layout.fillWidth: true
                iconName: modelData.icon
                label: modelData.label
                showLabel: rail.wide
                active: rail.host.currentPage === modelData.page
                onClicked: rail.host.gotoPage(modelData.page)
            }
        }
        Item { Layout.fillHeight: true }
        NavButton {
            objectName: "railToggle"
            Layout.fillWidth: true
            iconName: rail.wide ? "collapse" : "expand"
            label: rail.wide ? qsTr("Collapse the menu") : qsTr("Expand the menu")
            showLabel: rail.wide
            onClicked: rail.host.menuWide = !rail.host.menuWide
        }
    }
}
