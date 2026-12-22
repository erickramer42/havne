import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Item {
    id: drawer
    objectName: "navDrawer"
    required property Main host
    required property var pages
    readonly property bool open: drawer.host.menuOpen

    visible: drawer.open

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Theme.bg, 0.6)
        MouseArea {
            anchors.fill: parent
            onClicked: drawer.host.menuOpen = false
        }
    }

    Rectangle {
        id: panel
        width: Math.min(280, drawer.width * 0.8)
        height: parent.height
        color: Theme.surface
        Rectangle {
            anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
            width: 1
            color: Theme.hairline
        }
        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: drawer.host.insetTop + 8
            anchors.bottomMargin: drawer.host.insetBottom + 8
            anchors.rightMargin: 1
            spacing: 0

            Label {
                textFormat: Text.PlainText
                Layout.leftMargin: 20
                Layout.bottomMargin: 8
                Layout.preferredHeight: 40
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Havne")
                font.pixelSize: Theme.fontEmphasis
                font.weight: Font.DemiBold
                color: Theme.text
            }

            Repeater {
                model: drawer.pages
                delegate: AbstractButton {
                    id: item
                    required property var modelData
                    readonly property bool active: drawer.host.currentPage === modelData.page
                    objectName: "drawer_" + modelData.icon
                    Layout.fillWidth: true
                    implicitHeight: Math.max(48, Theme.touchTarget)
                    hoverEnabled: true
                    Accessible.name: modelData.label
                    onClicked: {
                        drawer.host.gotoPage(modelData.page)
                        drawer.host.menuOpen = false
                    }
                    background: Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.topMargin: 2
                        anchors.bottomMargin: 2
                        radius: Theme.radius
                        color: item.active ? Theme.elevated
                             : item.hovered ? Qt.alpha(Theme.primary, 0.08)
                             : "transparent"
                        border.width: item.visualFocus ? 2 : 0
                        border.color: Theme.text
                    }
                    contentItem: RowLayout {
                        spacing: 16
                        Item { Layout.preferredWidth: 4 }
                        NavIcon {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            name: item.modelData.icon
                            color: item.active ? Theme.primary : Theme.textDim
                        }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: item.modelData.label
                            elide: Text.ElideRight
                            color: item.active ? Theme.text : Theme.textDim
                            font.weight: item.active ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
            Item { Layout.fillHeight: true }
        }
    }
}
