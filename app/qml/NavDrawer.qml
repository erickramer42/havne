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
    onVisibleChanged: {
        if (drawer.visible)
            list.itemAt(Math.max(0, drawer.pages.findIndex(p => p.page === drawer.host.currentPage)))
                ?.forceActiveFocus()
    }
    Keys.onEscapePressed: drawer.host.menuOpen = false

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Theme.bg, 0.6)
        MouseArea {
            objectName: "navDrawerScrim"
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

        Flickable {
            anchors.fill: parent
            anchors.topMargin: drawer.host.insetTop + 8
            anchors.bottomMargin: drawer.host.insetBottom + 8
            anchors.rightMargin: 1
            contentHeight: column.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ColumnLayout {
                id: column
                width: parent.width
                spacing: 0

                Label {
                    textFormat: Text.PlainText
                    Layout.leftMargin: 20
                    Layout.preferredHeight: 40
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Havne")
                    font.pixelSize: Theme.fontEmphasis
                    font.weight: Font.DemiBold
                    color: Theme.text
                }

                Repeater {
                    id: list
                    model: drawer.pages
                    delegate: NavButton {
                        required property var modelData
                        objectName: "drawer_" + modelData.icon
                        Layout.fillWidth: true
                        iconName: modelData.icon
                        label: modelData.label
                        active: drawer.host.currentPage === modelData.page
                        onClicked: {
                            drawer.host.gotoPage(modelData.page)
                            drawer.host.menuOpen = false
                        }
                    }
                }
            }
        }
    }
}
