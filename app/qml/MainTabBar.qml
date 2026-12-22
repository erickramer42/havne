
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Item {
    id: tabSlot
    required property Main host
    property alias bar: tabBar

    component BarTouch: MouseArea {
        enabled: tabSlot.host.driving
        onPressed: mouse => {
            tabSlot.host.dashboardItem.drivePart.barTouched()
            mouse.accepted = false
        }
    }

    readonly property bool iconTabs: tabSlot.host.menuStyle === "rail"
    visible: tabSlot.host.isCompact && tabSlot.host.menuStyle !== "drawer"
    Layout.fillWidth: true
    Layout.preferredHeight: tabSlot.host.driving ? 0 : tabBar.height
    z: 1
    TabBar {
        id: tabBar
        objectName: "tabBar"
        visible: !tabSlot.host.driving || tabSlot.host.barsShown > 0
        width: parent.width
        height: (tabSlot.iconTabs ? 56 : Theme.touchTarget) + Theme.barGap + tabSlot.host.insetBottom
        y: tabSlot.host.driving ? -height * tabSlot.host.barsShown : 0
        spacing: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: 0
        rightPadding: 0

        background: Rectangle {
            objectName: "tabBarBackground"
            color: Theme.surface
            Rectangle {
                objectName: "tabBarHairline"
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 1
                color: Theme.hairline
            }
        }

        Repeater {
            model: tabSlot.host.tabs
            delegate: TabButton {
                id: btn
                required property var modelData
                objectName: "tab_" + modelData.page
                text: modelData.label
                implicitHeight: tabSlot.iconTabs ? 56 : Theme.touchTarget
                checked: tabSlot.host.currentPage === modelData.page
                onClicked: {
                    if (tabSlot.host.driving)
                        tabSlot.host.dashboardItem.drivePart.leaveDrive(true)
                    tabSlot.host.gotoPage(modelData.page)
                }
                leftPadding: 4
                rightPadding: 4
                contentItem: Column {
                    spacing: 2
                    topPadding: tabSlot.iconTabs ? 6 : 0
                    NavIcon {
                        visible: tabSlot.iconTabs
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 24
                        height: 24
                        name: btn.modelData.icon
                        color: btn.checked ? (Theme.nightActive ? Theme.text : Theme.primary) : Theme.textDim
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "tabLabel_" + btn.modelData.page
                        width: parent.width
                        height: tabSlot.iconTabs ? implicitHeight : btn.availableHeight
                        text: btn.text
                        font.pixelSize: tabSlot.iconTabs || btn.width < 64 ? Theme.fontCaption : Theme.fontBody
                        font.weight: btn.checked ? Font.DemiBold : Font.Normal
                        color: btn.checked ? Theme.text : Theme.textDim
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                background: Rectangle {
                    color: "transparent"
                    border.width: btn.visualFocus ? 2 : 0
                    border.color: Theme.text
                    Rectangle {
                        objectName: "tabMark_" + btn.modelData.page
                        visible: btn.checked
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        width: 32
                        height: 3
                        color: Theme.nightActive ? Theme.text : Theme.primary
                    }
                }
            }
        }
    }
    BarTouch { y: tabBar.y; width: tabBar.width; height: tabBar.height; visible: tabBar.visible }
}
